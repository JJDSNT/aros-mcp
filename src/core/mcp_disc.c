/* mcp_disc - see mcp_disc.h. */
#include "mcp_disc.h"
#include <stdio.h>
#include <string.h>

static void copy(char *dst, size_t cap, const char *src)
{
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; i++)
        dst[i] = src[i] >= 0x20 && src[i] < 0x7F ? src[i] : '?';
    dst[i] = 0;
}

void mcp_disc_init(mcp_disc *d, mcp_disc_item *items, int cap, int misses)
{
    memset(d, 0, sizeof *d);
    d->items = items;
    d->cap = cap > 0 ? cap : 0;
    d->misses = misses > 0 ? misses : 1;
    if (items && cap > 0) memset(items, 0, (size_t)cap * sizeof *items);
}

int mcp_disc_key(const mcp_disc_item *e, char out[MCP_DISC_KEY])
{
    char where[64];
    size_t i;
    int n;
    out[0] = 0;
    if (!e->port || e->path[0] != '/' || (!e->has_ipv4 && !e->host[0])) return -1;
    for (i = 0; e->path[i]; i++)
        if (e->path[i] <= 0x20 || e->path[i] >= 0x7F) return -1;
    if (e->has_ipv4)
        snprintf(where, sizeof where, "%lu.%lu.%lu.%lu", (unsigned long)(e->ipv4 >> 24) & 255, (unsigned long)(e->ipv4 >> 16) & 255,
                 (unsigned long)(e->ipv4 >> 8) & 255, (unsigned long)e->ipv4 & 255);
    else {
        for (i = 0; e->host[i]; i++)
            if (e->host[i] <= 0x20 || e->host[i] >= 0x7F || e->host[i] == '/' || e->host[i] == '@') return -1;
        if (i >= sizeof where) return -1;
        for (i = 0; e->host[i]; i++) where[i] = (char)(e->host[i] >= 'A' && e->host[i] <= 'Z' ? e->host[i] + 32 : e->host[i]);
        where[i] = 0;
        if (i && where[i - 1] == '.') where[i - 1] = 0;   /* "arosbox.local." and "arosbox.local" are one */
    }
    n = snprintf(out, MCP_DISC_KEY, "https://%s:%u%s", where, (unsigned)e->port, e->path);
    if (n < 0 || n >= MCP_DISC_KEY) { out[0] = 0; return -1; }
    return 0;
}

void mcp_disc_begin(mcp_disc *d)
{
    d->run++;
    d->dropped_this_run = 0;
}

static void drop_at(mcp_disc *d, int i, mcp_disc_event ev, void *ctx)
{
    mcp_disc_item gone = d->items[i];
    d->items[i] = d->items[--d->count];
    memset(&d->items[d->count], 0, sizeof d->items[d->count]);
    if (ev) ev(ctx, MCP_DISC_REMOVED, &gone);
}

int mcp_disc_seen(mcp_disc *d, const mcp_disc_item *e, mcp_disc_event ev, void *ctx)
{
    mcp_disc_item in;
    int i;
    memset(&in, 0, sizeof in);
    copy(in.name, sizeof in.name, e->name);
    copy(in.host, sizeof in.host, e->host);
    copy(in.path, sizeof in.path, e->path);
    copy(in.version, sizeof in.version, e->version);
    in.port = e->port;
    in.has_ipv4 = e->has_ipv4;
    in.ipv4 = e->ipv4;
    if (mcp_disc_key(&in, in.key)) return -1;
    for (i = 0; i < d->count; i++)
        if (!strcmp(d->items[i].key, in.key)) break;
    if (e->removed) {                                  /* decided at the end of the run: another name may hold it */
        if (i < d->count) d->items[i].withdrawn_run = d->run;
        return 0;
    }
    if (i < d->count) {
        mcp_disc_item *it = &d->items[i];
        int changed = it->seen_run != d->run &&       /* a second name for it in one run is not a change */
                      (strcmp(it->name, in.name) || strcmp(it->host, in.host) || strcmp(it->version, in.version));
        if (changed) {
            memcpy(it->name, in.name, sizeof it->name);
            memcpy(it->host, in.host, sizeof it->host);
            memcpy(it->version, in.version, sizeof it->version);
        }
        it->misses = 0;
        it->seen_run = d->run;
        if (changed && ev) ev(ctx, MCP_DISC_CHANGED, it);
        return 0;
    }
    if (d->count >= d->cap) {
        d->dropped++;
        if (!d->dropped_this_run++ && ev) ev(ctx, MCP_DISC_DROPPED, &in);   /* said once a run */
        return 1;
    }
    in.seen_run = d->run;
    d->items[d->count] = in;
    if (ev) ev(ctx, MCP_DISC_ADDED, &d->items[d->count]);
    d->count++;
    return 0;
}

void mcp_disc_end(mcp_disc *d, int ok, mcp_disc_event ev, void *ctx)
{
    int i;
    if (!ok) { d->runs_failed++; return; }           /* a failed run ages nothing and removes nothing */
    d->runs_ok++;
    for (i = 0; i < d->count;) {
        mcp_disc_item *it = &d->items[i];
        if (it->seen_run != d->run && (it->withdrawn_run == d->run || ++it->misses >= d->misses)) { drop_at(d, i, ev, ctx); continue; }
        i++;
    }
}
