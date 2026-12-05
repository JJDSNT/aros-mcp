/* Inside mcp.library only. */
#ifndef MCPLIB_INT_H
#define MCPLIB_INT_H
#include <exec/libraries.h>
#include <dos/bptr.h>
#include "../net/mcp_loop.h"
#include "../core/mcp_prov.h"
#include "mcplib_priv.h"

struct McpBase {
    struct Library b_lib;
    BPTR b_seglist;
    ULONG b_holds;                  /* internal references: endpoints not disposed */
    ULONG b_opens, b_closes, b_refused, b_endpoints;
};

typedef struct mcp_ep mcp_ep;
mcp_ep *ep_create(struct McpBase *b, struct TagItem *tags);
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
typedef struct mcp_ccall mcp_ccall;
mcp_ccall *call_create(struct TagItem *tags);
LONG call_run(mcp_ccall *c, const char *method, const char *tool, const char *args);
LONG call_cancel(mcp_ccall *c, const uint64_t *turn);
LONG call_turn(mcp_ccall *c, uint64_t *out);
IPTR call_query(mcp_ccall *c, ULONG what);
LONG call_answer(mcp_ccall *c, const char **text, ULONG *len);
LONG call_dispose(mcp_ccall *c);
LONG prov_set_wake(mcp_session *s, const uint64_t *gen, struct Task *task, ULONG mask);
#endif
