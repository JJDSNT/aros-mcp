/* mcp_disc - a bounded directory of MCP endpoints found by repeated discovery runs (ISSUE-0024
 * O6). Platform-neutral: the caller runs the discovery (on AROS, McpFindRun of mcp.library) and
 * hands each run's entries here; this keeps what is known across runs and says what changed.
 *
 *   mcp_disc_init(&d, items, cap, misses);          a table the caller owns, no allocation
 *   mcp_disc_begin(&d);                             a run starts
 *   mcp_disc_seen(&d, &e, ev, ctx);                 each entry the run gave (withdrawn ones too)
 *   mcp_disc_end(&d, ok, ev, ctx);                  the run ended; ok: it completed (not refused,
 *                                                    cancelled or without DNS-SD)
 *
 * Identity is the endpoint, not the announced name: https://ADDRESS:PORT/PATH, with the first IPv4
 * address when there is one, else the announced host. One endpoint announced on two interfaces, or
 * under two names, is one entry. The scheme is https: under draft-jakab-dawn-agent-discovery-mdns
 * an announced endpoint is https (a plaintext lab endpoint is configured by hand, never inferred).
 *
 * An entry is removed when a run reports it withdrawn and no other name of it was seen in that run,
 * or when `misses` completed runs in a row did not see it (a run is a snapshot and may miss an instance). A failed run ages nothing. When the
 * table is full, a new endpoint is not kept and `dropped` counts it.
 *
 * Discovery is not trust: nothing here contacts anything, and no field is a credential. All text
 * is copied printable ASCII only, truncated to its field. */
#ifndef MCP_DISC_H
#define MCP_DISC_H
#include <stddef.h>
#include <stdint.h>

#define MCP_DISC_KEY 160

typedef struct {
    char key[MCP_DISC_KEY];         /* https://address:port/path */
    char name[64];                  /* the instance, as announced */
    char host[256];                 /* the SRV target, e.g. "arosbox.local": the name TLS verifies */
    char path[128];
    char version[24];               /* TXT proto-ver, may be empty */
    uint16_t port;
    int has_ipv4;
    uint32_t ipv4;                  /* host order */
    int removed;                    /* input only: withdrawn during the run */
    int misses;                     /* completed runs in a row without it */
    unsigned long seen_run;
    unsigned long withdrawn_run;    /* the run that reported a name of it withdrawn */
} mcp_disc_item;

enum { MCP_DISC_ADDED = 1, MCP_DISC_CHANGED, MCP_DISC_REMOVED, MCP_DISC_DROPPED };

typedef void (*mcp_disc_event)(void *ctx, int kind, const mcp_disc_item *it);

typedef struct {
    mcp_disc_item *items;
    int cap, count, misses;
    unsigned long run, runs_ok, runs_failed, dropped;
    int dropped_this_run;
} mcp_disc;

void mcp_disc_init(mcp_disc *d, mcp_disc_item *items, int cap, int misses);
void mcp_disc_begin(mcp_disc *d);
/* e: name, host, path, version, port, has_ipv4, ipv4, removed (key is computed). 0 taken or
 * removed, -1 ignored (an unusable entry: no path starting with "/", no host, no port), 1 dropped. */
int mcp_disc_seen(mcp_disc *d, const mcp_disc_item *e, mcp_disc_event ev, void *ctx);
void mcp_disc_end(mcp_disc *d, int ok, mcp_disc_event ev, void *ctx);
/* The key of an entry (https://...), into out (MCP_DISC_KEY). 0, or -1 when unusable. */
int mcp_disc_key(const mcp_disc_item *e, char out[MCP_DISC_KEY]);
#endif
