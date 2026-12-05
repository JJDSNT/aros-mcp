/* Inside mcp.library only. */
#ifndef MCPLIB_INT_H
#define MCPLIB_INT_H
#include <exec/libraries.h>
#include <dos/bptr.h>
#include "../net/mcp_loop.h"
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
#endif
