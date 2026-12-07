/* mcp_watch - discovery of MCP endpoints followed over time, on AROS (ISSUE-0024 O6).
 *
 * A process of its own runs McpFindRun (mcp.library) for run_ms, every every_ms, and keeps what it
 * found in a bounded directory (src/core/mcp_disc): added, changed and removed endpoints become
 * events in a bounded queue, and the owner's signal is set. The owner's task never browses and never
 * waits on DNS-SD. Polling, not a change notification from the library: McpFind's ABI is unchanged.
 *
 *   w = mcp_watch_start(&cfg, &why);          the caller has opened mcp.library (McpLibBase)
 *   Wait(mcp_watch_mask(w) | ...);
 *   while (mcp_watch_take(w, &ev)) ...;        events in order. The queue holds what one run can say
 *                                              (2 * cap + 1); a consumer slower than a run loses
 *                                              events, counted, and mcp_watch_snapshot() gives the
 *                                              table at any time
 *   mcp_watch_stop(w);                         cancels the run under way (McpFindCancel), joins
 *
 * Nothing found is contacted, and no field is a credential. Every URL is https (the draft); a
 * plaintext lab endpoint is configured by hand elsewhere. Generic: no application is known here. */
#ifndef MCP_WATCH_H
#define MCP_WATCH_H
#include <exec/types.h>
#include "../core/mcp_disc.h"

#define MCP_WATCH_MAX 256

typedef struct {
    int cap;                        /* endpoints kept, 1 to MCP_WATCH_MAX; 0: 32 */
    ULONG run_ms;                   /* each McpFindRun; 0: 3000 */
    ULONG every_ms;                 /* pause between runs; 0: 5000 */
    int misses;                     /* completed runs without an endpoint before it is removed; 0: 2 */
} mcp_watch_cfg;

typedef struct {
    int kind;                       /* MCP_DISC_ADDED, _CHANGED, _REMOVED, _DROPPED */
    mcp_disc_item it;
} mcp_watch_ev;

typedef struct {
    unsigned long runs_ok, runs_failed, dropped, lost_events;
    int count, cap;
    LONG last_rc;                   /* MCPR_ of the last run */
} mcp_watch_stats;

typedef struct mcp_watch mcp_watch;

mcp_watch *mcp_watch_start(const mcp_watch_cfg *cfg, const char **why);
ULONG mcp_watch_mask(mcp_watch *w);
int mcp_watch_take(mcp_watch *w, mcp_watch_ev *ev);
/* Copies up to max entries of the table; the number copied. */
int mcp_watch_snapshot(mcp_watch *w, mcp_disc_item *out, int max);
void mcp_watch_stats_get(mcp_watch *w, mcp_watch_stats *s);
void mcp_watch_stop(mcp_watch *w);
#endif
