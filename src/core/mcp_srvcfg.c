/* mcp_srvcfg - see mcp_srvcfg.h. */
#include "mcp_srvcfg.h"
#include "mcp_srvlist.h"            /* mcp_url_norm */
#include <stdio.h>
#include <string.h>

void mcp_srvcfg_init(mcp_srvcfg *c, mcp_sc_entry *e, int cap)
{
    memset(c, 0, sizeof *c);
    c->e = e;
    c->cap = e && cap > 0 ? cap : 0;
}

int mcp_sc_name_ok(const char *name)
{
    size_t i;
    if (!name || !*name) return 0;
    for (i = 0; name[i]; i++) {
        char ch = name[i];
        if (i >= MCP_SC_NAME - 1) return 0;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'))
            return 0;
    }
    return 1;
}

void mcp_sc_name_from(const char *instance, char *out, size_t n)
{
    size_t w = 0;
    int dash = 0;
    if (!n) return;
    for (; instance && *instance && w + 1 < n && w < MCP_SC_NAME - 1; instance++) {
        char ch = *instance;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_') {
            out[w++] = ch;
            dash = 0;
        } else if (w && !dash) {        /* any run of other bytes becomes one '-' */
            out[w++] = '-';
            dash = 1;
        }
    }
    while (w && out[w - 1] == '-') w--;
    out[w] = 0;
}

static int path_ok(const char *p)
{
    size_t i;
    if (!p) return 1;
    for (i = 0; p[i]; i++)
        if (i >= MCP_SC_PATH - 1 || (unsigned char)p[i] < 0x20 || (unsigned char)p[i] >= 0x7F) return 0;
    return 1;
}

static int url_ok(const char *url, int origin)
{
    char k[MCP_SL_URL];
    if (!url || strlen(url) >= MCP_SC_URL || mcp_url_norm(url, k, sizeof k)) return 0;
    if (!strncmp(url, "http://", 7) && origin != MCP_SC_MANUAL) return 0;   /* discovered means https */
    return 1;
}

int mcp_srvcfg_set(mcp_srvcfg *c, const char *name, const char *url, const char *tokenfile, int origin)
{
    return mcp_srvcfg_set_access(c, name, url, tokenfile, origin, MCP_SC_DIRECT);
}

int mcp_srvcfg_set_access(mcp_srvcfg *c, const char *name, const char *url, const char *tokenfile, int origin, int access)
{
    mcp_sc_entry *e = (mcp_sc_entry *)mcp_srvcfg_find(c, name);
    if (!mcp_sc_name_ok(name) || (origin != MCP_SC_MANUAL && origin != MCP_SC_FOUND) || !url_ok(url, origin) || !path_ok(tokenfile) ||
        (access != MCP_SC_DIRECT && access != MCP_SC_BRIDGE)) {
        c->refused++;
        return -1;
    }
    if (!e) {
        if (c->count >= c->cap) return 1;
        e = &c->e[c->count++];
    }
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    snprintf(e->url, sizeof e->url, "%s", url);
    snprintf(e->tokenfile, sizeof e->tokenfile, "%s", tokenfile ? tokenfile : "");
    e->origin = origin;
    e->access = access;
    return 0;
}

int mcp_srvcfg_remove(mcp_srvcfg *c, const char *name)
{
    int i;
    for (i = 0; i < c->count; i++)
        if (!strcmp(c->e[i].name, name)) {
            memmove(&c->e[i], &c->e[i + 1], (size_t)(c->count - i - 1) * sizeof c->e[0]);
            c->count--;
            return 0;
        }
    return -1;
}

const mcp_sc_entry *mcp_srvcfg_find(const mcp_srvcfg *c, const char *name)
{
    int i;
    for (i = 0; name && i < c->count; i++)
        if (!strcmp(c->e[i].name, name)) return &c->e[i];
    return NULL;
}

int mcp_srvcfg_parse(mcp_srvcfg *c, const char *text, size_t len)
{
    size_t i = 0;
    int version = 0;
    c->count = 0;
    while (i < len) {
        char line[MCP_SC_NAME + MCP_SC_URL + MCP_SC_PATH + 24], *f[5], *p;
        size_t e = i, ll;
        int nf = 0;
        while (e < len && text[e] != '\n') e++;
        ll = e - i;
        if (ll && text[i + ll - 1] == '\r') ll--;
        if (ll >= sizeof line) { c->refused++; i = e + 1; continue; }
        memcpy(line, text + i, ll);
        line[ll] = 0;
        i = e + 1;
        if (!ll || line[0] == '#') continue;
        if (!version) {
            if (!strcmp(line, "mcp-servers 1")) version = 1;
            else if (!strcmp(line, "mcp-servers 2")) version = 2;
            else { c->count = 0; return -1; }
            continue;
        }
        for (p = line; nf < 5; nf++) {
            f[nf] = p;
            p = strchr(p, '\t');
            if (!p) { nf++; break; }
            *p++ = 0;
        }
        if (nf != 3 + version || (strcmp(f[3], "manual") && strcmp(f[3], "found")) ||
            (version == 2 && strcmp(f[4], "direct") && strcmp(f[4], "bridge"))) { c->refused++; continue; }
        if (mcp_srvcfg_find(c, f[0])) { c->refused++; continue; }          /* a name twice: the first kept */
        if (mcp_srvcfg_set_access(c, f[0], f[1], f[2], !strcmp(f[3], "found") ? MCP_SC_FOUND : MCP_SC_MANUAL,
                                  version == 2 && !strcmp(f[4], "bridge") ? MCP_SC_BRIDGE : MCP_SC_DIRECT) == 1) {
            c->refused++;
            continue;
        }
    }
    return version ? c->count : -1;
}

size_t mcp_srvcfg_format(const mcp_srvcfg *c, char *out, size_t n)
{
    size_t w = 0;
    int i, k, v2 = 0;
    if (!n) return 0;
    for (i = 0; i < c->count; i++) v2 |= c->e[i].access == MCP_SC_BRIDGE;
    k = snprintf(out, n, "# MCP servers this front end manages; no secrets (token files by path only)\nmcp-servers %d\n", v2 ? 2 : 1);
    if (k < 0 || (size_t)k >= n) { out[0] = 0; return 0; }
    w = (size_t)k;
    for (i = 0; i < c->count; i++) {
        const mcp_sc_entry *e = &c->e[i];
        k = snprintf(out + w, n - w, v2 ? "%s\t%s\t%s\t%s\t%s\n" : "%s\t%s\t%s\t%s\n", e->name, e->url, e->tokenfile,
                     e->origin == MCP_SC_FOUND ? "found" : "manual", e->access == MCP_SC_BRIDGE ? "bridge" : "direct");
        if (k < 0 || (size_t)k >= n - w) { out[0] = 0; return 0; }
        w += (size_t)k;
    }
    return w;
}

int mcp_srvcfg_token(const char *path, char *buf, size_t n)
{
    FILE *f;
    size_t len = 0, s = 0, i;
    int ch;
    if (!n) return -1;
    buf[0] = 0;
    if (!path || !*path || !(f = fopen(path, "rb"))) return -1;
    setvbuf(f, NULL, _IONBF, 0);                        /* no copy of the token left in stdio's buffer */
    while ((ch = fgetc(f)) != EOF) {
        if (len + 1 >= n) { len = n; break; }           /* too long: refused, not cut */
        buf[len++] = (char)ch;
    }
    fclose(f);
    if (len >= n) { memset(buf, 0, n); return -1; }
    while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ' || buf[len - 1] == '\t')) len--;
    while (s < len && (buf[s] == ' ' || buf[s] == '\t')) s++;
    for (i = s; i < len; i++)
        if ((unsigned char)buf[i] <= 0x20 || (unsigned char)buf[i] >= 0x7F) { memset(buf, 0, n); return -1; }
    if (s == len) { memset(buf, 0, n); return -1; }
    memmove(buf, buf + s, len - s);
    memset(buf + (len - s), 0, n - (len - s));
    return 0;
}
