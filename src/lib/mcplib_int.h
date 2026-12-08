/* Inside mcp.library only. */
#ifndef MCPLIB_INT_H
#define MCPLIB_INT_H
#include <exec/libraries.h>
#include <dos/bptr.h>
#include "../net/mcp_loop.h"
#include "../core/mcp_prov.h"
#include "mcplib_priv.h"
#include "mcplib_hub.h"

#include <exec/lists.h>
#include <utility/hooks.h>

#define MAX_OPENERS 16
#define MCP_HTTP_HOST_BYTES 80

struct McpBase {
    struct Library b_lib;
    BPTR b_seglist;
    ULONG b_holds;                  /* internal references: endpoints not disposed */
    ULONG b_opens, b_closes, b_refused, b_endpoints;
    /* L5: who holds what, by task identity (GetETaskID), under Forbid() */
    struct MinList b_eps, b_calls, b_finds, b_async, b_managed;
    ULONG b_nasync, b_nmanaged;
    struct { ULONG id, count; } b_openers[MAX_OPENERS];
    ULONG b_untracked;              /* opens the table had no room for: never recovered */
    ULONG b_recovered;              /* opens of dead tasks taken off */
    ULONG b_reclaimed;              /* abandoned endpoints freed */
    ULONG b_running;                /* calls running now: not quiescent */
    ULONG b_ncalls;                 /* call blocks alive */
    APTR b_taskres;
    struct Hook b_hook;
    int b_hooked;
};

/* Inside the library: what the task-gone hook, the expunge and the reclaim share. */
void lib_orphan_by(struct McpBase *b, ULONG id);
void lib_task_gone(struct McpBase *b, ULONG id);
int lib_reclaim(struct McpBase *b);
ULONG lib_why(struct McpBase *b);

typedef struct mcp_ep mcp_ep;
mcp_ep *ep_create(struct McpBase *b, struct TagItem *tags);
void ep_task_gone(mcp_ep *e, ULONG id);
int ep_reclaimable(mcp_ep *e);
int ep_orphaned(mcp_ep *e);
int ep_pinned(mcp_ep *e);
void ep_free(mcp_ep *e);
const char *ep_add_tool(mcp_ep *e, struct TagItem *tags);
const char *ep_start(mcp_ep *e);
LONG ep_stop(mcp_ep *e);
LONG ep_dispose(mcp_ep *e);
IPTR ep_query(mcp_ep *e, ULONG what);
void *ep_session_open(mcp_ep *e, struct TagItem *tags);
void ep_session_gone(void *s, LONG ended);
IPTR ep_session_query(void *s, ULONG what);
LONG ep_session_gen(void *s, uint64_t *out);
mcp_pcall *prov_take(mcp_session *s, const uint64_t *gen);
LONG prov_answer(mcp_pcall *c, const uint64_t *serial, ULONG len, LONG err);
LONG prov_close(mcp_session *s, const uint64_t *gen);
LONG prov_over(mcp_session *s, const uint64_t *gen);
LONG prov_wanted(mcp_pcall *c, const uint64_t *serial);
void prov_signal(mcp_session *s, const uint64_t *gen);
typedef struct mcp_find mcp_find;
mcp_find *find_create(struct McpBase *b, struct TagItem *tags);
LONG find_run(mcp_find *f, ULONG ms);
LONG find_cancel(mcp_find *f, const uint64_t *turn);
LONG find_turn(mcp_find *f, uint64_t *out);
LONG find_count(mcp_find *f);
LONG find_entry(mcp_find *f, ULONG i, struct McpFound *out);
LONG find_dispose(mcp_find *f);
void find_task_gone(mcp_find *f, ULONG id);
void find_free(mcp_find *f);
typedef struct mcp_ccall mcp_ccall;
mcp_ccall *call_create(struct McpBase *b, struct TagItem *tags);
void call_task_gone(mcp_ccall *c, ULONG id);
void call_free(mcp_ccall *c);
LONG call_run(mcp_ccall *c, const char *method, const char *tool, const char *args);
LONG call_run_until(mcp_ccall *c, const char *method, const char *tool, const char *args, uint32_t deadline);
LONG call_cancel(mcp_ccall *c, const uint64_t *turn);
LONG call_turn(mcp_ccall *c, uint64_t *out);
IPTR call_query(mcp_ccall *c, ULONG what);
LONG call_answer(mcp_ccall *c, const char **text, ULONG *len);
LONG call_dispose(mcp_ccall *c);
LONG prov_set_wake(mcp_session *s, const uint64_t *gen, struct Task *task, ULONG mask);
typedef struct mcp_async mcp_async;
mcp_async *async_create(struct McpBase *b, struct TagItem *tags);
LONG async_submit(mcp_async *a, const struct McpAsyncRequest *request, uint64_t *out);
LONG async_cancel(mcp_async *a, const uint64_t *id);
LONG async_take(mcp_async *a, struct McpAsyncResult *out);
LONG async_release(mcp_async *a, const uint64_t *id);
LONG async_close(mcp_async *a);
void async_task_gone(mcp_async *a, ULONG id);
typedef struct mcp_managed mcp_managed;
mcp_managed *managed_create(struct McpBase *, struct TagItem *);
LONG managed_add(mcp_managed *, const mcp_hub_server *, const char **);
LONG managed_peer_action(mcp_managed *, ULONG, ULONG);
LONG managed_info(mcp_managed *, ULONG, struct McpHubInfo *);
LONG managed_catalog(mcp_managed *, ULONG, struct McpHubBuffer *);
LONG managed_submit(mcp_managed *, ULONG, const char *, const char *, LONG *);
LONG managed_cancel(mcp_managed *, ULONG);
LONG managed_take(mcp_managed *, struct McpHubResult *, struct McpHubBuffer *);
LONG managed_close(mcp_managed *);
void managed_task_gone(mcp_managed *, ULONG);
#endif
