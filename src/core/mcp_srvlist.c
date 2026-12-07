/* mcp_srvlist - see mcp_srvlist.h. */
#include "mcp_srvlist.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy(char *dst, size_t cap, const char *src)
{
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; i++)
        dst[i] = src[i] >= 0x20 && src[i] < 0x7F ? src[i] : '?';
    dst[i] = 0;
}

int mcp_url_norm(const char *url, char *out, size_t n)
{
    const char *p, *h, *he, *path;
    char host[128];
    unsigned long port;
    size_t hl, i;
    int https, w;
    if (n) out[0] = 0;
    if (!url) return -1;
    if (!strncmp(url, "https://", 8)) { https = 1; p = url + 8; }
    else if (!strncmp(url, "http://", 7)) { https = 0; p = url + 7; }
    else return -1;
    for (i = 0; url[i]; i++)
        if ((unsigned char)url[i] <= 0x20 || (unsigned char)url[i] >= 0x7F) return -1;
    h = p;
    he = h + strcspn(h, "/?#");
    if (memchr(h, '@', (size_t)(he - h))) return -1;            /* user info: never */
    path = he;
    if (*h == '[') {                                            /* [v6]:port */
        const char *rb = memchr(h, ']', (size_t)(he - h));
        if (!rb) return -1;
        hl = (size_t)(rb + 1 - h);
        p = rb + 1;
    } else {
        const char *c = memchr(h, ':', (size_t)(he - h));
        hl = (size_t)((c ? c : he) - h);
        p = c ? c : he;
    }
    if (!hl || hl >= sizeof host) return -1;
    for (i = 0; i < hl; i++) host[i] = (char)(h[i] >= 'A' && h[i] <= 'Z' ? h[i] + 32 : h[i]);
    host[hl] = 0;
    if (hl > 1 && host[hl - 1] == '.') host[--hl] = 0;
    if (p < he && *p == ':') {
        char *end;
        if (p + 1 == he) return -1;
        port = strtoul(p + 1, &end, 10);
        if (end != he || !port || port > 65535) return -1;
    } else port = https ? 443 : 80;
    {
        size_t pl = strcspn(path, "?#");               /* no query or fragment; no path is "/" */
        if (pl) w = snprintf(out, n, "%s://%s:%lu%.*s", https ? "https" : "http", host, port, (int)pl, path);
        else w = snprintf(out, n, "%s://%s:%lu/", https ? "https" : "http", host, port);
    }
    if (w < 0 || (size_t)w >= n) { if (n) out[0] = 0; return -1; }
    return 0;
}

void mcp_srvlist_init(mcp_srvlist *l, mcp_sl_row *rows, int cap, const char *const *tags, int ntags)
{
    memset(l, 0, sizeof *l);
    l->rows = rows;
    l->cap = rows && cap > 0 ? cap : 0;
    l->tags = tags;
    l->ntags = ntags < 0 ? 0 : ntags > MCP_SL_ORIGINS ? MCP_SL_ORIGINS : ntags;
}

void mcp_srvlist_clear(mcp_srvlist *l)
{
    l->count = 0;
    l->dropped = l->refused = 0;
}

static int same(const mcp_sl_row *r, const char *k)
{
    return *k && (!strcmp(r->key, k) || (*r->key2 && !strcmp(r->key2, k)));
}

/* Row b into row a (one endpoint known by its two keys from two sides), b removed. */
static void merge(mcp_srvlist *l, mcp_sl_row *a, mcp_sl_row *b)
{
    int o;
    for (o = 0; o < MCP_SL_ORIGINS; o++)
        if ((b->origins & 1u << o) && !(a->origins & 1u << o)) {
            memcpy(a->name[o], b->name[o], sizeof a->name[o]);
            memcpy(a->status[o], b->status[o], sizeof a->status[o]);
        }
    a->origins |= b->origins;
    if (!*a->key2 && strcmp(a->key, b->key)) memcpy(a->key2, b->key, sizeof a->key2);
    *b = l->rows[--l->count];
}

static void addkey(mcp_sl_row *r, const char *k)
{
    if (k && *k && strcmp(r->key, k) && !*r->key2) copy(r->key2, sizeof r->key2, k);
}

/* A row this origin's entry may join: the origin is not on it yet, or under the same name. One
 * origin's two names for one URL are two registrations (two credentials, say): two rows, so that
 * neither's state hides the other's. */
static int open_to(const mcp_sl_row *r, int origin, const char *name)
{
    return !(r->origins & 1u << origin) || !strcmp(r->name[origin], name ? name : "");
}

static int put(mcp_srvlist *l, int origin, const char *name, const char *k1, const char *k2, int url, const char *status)
{
    mcp_sl_row *r = NULL, *r2 = NULL;
    int i;
    for (i = 0; i < l->count; i++) {
        if (!open_to(&l->rows[i], origin, name)) continue;
        if (!r && same(&l->rows[i], k1)) r = &l->rows[i];
        else if (k2 && !r2 && same(&l->rows[i], k2)) r2 = &l->rows[i];
    }
    if (r && r2 && r != r2) {
        if (r2 == &l->rows[l->count - 1]) merge(l, r, r2);
        else { mcp_sl_row *last = &l->rows[l->count - 1]; merge(l, r, r2); if (r == last) r = r2; }
    } else if (!r) r = r2;
    if (!r) {
        if (l->count >= l->cap) { l->dropped++; return 1; }
        r = &l->rows[l->count++];
        memset(r, 0, sizeof *r);
        copy(r->key, sizeof r->key, k1);
    }
    r->url |= url;
    addkey(r, k1);
    addkey(r, k2);
    if (!(r->origins & 1u << origin) || !*r->name[origin]) {   /* the first name an origin gives is kept */
        copy(r->name[origin], sizeof r->name[origin], name);
        copy(r->status[origin], sizeof r->status[origin], status);
    }
    r->origins |= 1u << origin;
    return 0;
}

int mcp_srvlist_add(mcp_srvlist *l, int origin, const char *name, const char *url, const char *status)
{
    char k[MCP_SL_URL];
    if (origin < 0 || origin >= l->ntags) { l->refused++; return -1; }
    if (url && *url) {
        if (mcp_url_norm(url, k, sizeof k)) { l->refused++; return -1; }
    } else {
        if (!name || !*name) { l->refused++; return -1; }
        snprintf(k, sizeof k, "%s:%.*s", l->tags[origin], MCP_SL_NAME - 1, name);
    }
    return put(l, origin, name, k, NULL, url && *url, status);
}

int mcp_srvlist_add_found(mcp_srvlist *l, int origin, const mcp_disc_item *it, const char *status)
{
    char k2[MCP_SL_URL] = "";
    if (origin < 0 || origin >= l->ntags || !it->key[0]) { l->refused++; return -1; }
    if (it->host[0]) {
        char u2[512];                               /* room for the longest host and path: cut is refused */
        int w = snprintf(u2, sizeof u2, "https://%s:%u%s", it->host, (unsigned)it->port, it->path);
        if (w < 0 || (size_t)w >= MCP_SL_URL || mcp_url_norm(u2, k2, sizeof k2)) k2[0] = 0;
    }
    return put(l, origin, it->name, it->key, k2, 1, status);
}

static int byname(const void *a, const void *b)
{
    const mcp_sl_row *x = a, *y = b;
    const char *nx = "", *ny = "";
    int i;
    for (i = 0; i < MCP_SL_ORIGINS && !*nx; i++) nx = x->name[i];
    for (i = 0; i < MCP_SL_ORIGINS && !*ny; i++) ny = y->name[i];
    {
        int c = strcmp(nx, ny);
        return c ? c : strcmp(x->key, y->key);
    }
}

void mcp_srvlist_finish(mcp_srvlist *l)
{
    int i, j, o, p;
    for (i = 0; i < l->count; i++) l->rows[i].flags = 0;
    /* one name for two rows, from any origins: both flagged */
    for (i = 0; i < l->count; i++)
        for (j = i + 1; j < l->count; j++)
            for (o = 0; o < l->ntags; o++)
                for (p = 0; p < l->ntags; p++)
                    if (*l->rows[i].name[o] && !strcmp(l->rows[i].name[o], l->rows[j].name[p])) {
                        l->rows[i].flags |= MCP_SL_CLASH;
                        l->rows[j].flags |= MCP_SL_CLASH;
                    }
    if (l->count > 1) qsort(l->rows, (size_t)l->count, sizeof *l->rows, byname);
}

void mcp_srvlist_label(const mcp_srvlist *l, const mcp_sl_row *r, char *buf, size_t n)
{
    size_t w = 0;
    const char *first = "";
    int o, any = 0;
    if (!n) return;
    buf[0] = 0;
    for (o = 0; o < l->ntags && !*first; o++) if (r->origins & 1u << o) first = r->name[o];
#define ADD(...) do { int k_ = snprintf(buf + w, n - w, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= n - w) { w = n - 1; goto out; } w += (size_t)k_; } while (0)
    ADD("%s:", first);
    for (o = 0; o < l->ntags; o++) {
        if (!(r->origins & 1u << o)) continue;
        ADD("%s %s", any++ ? "," : "", l->tags[o]);
        if (*r->name[o] && strcmp(r->name[o], first)) ADD(" as %s", r->name[o]);
        if (*r->status[o]) ADD(" %s", r->status[o]);
    }
    if (r->url) ADD(" - %s", r->key);
    if (r->flags & MCP_SL_CLASH) ADD(" [name clash]");
#undef ADD
out:
    buf[n - 1] = 0;
}
