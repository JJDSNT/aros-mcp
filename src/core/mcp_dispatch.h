/* Common execution of one pooled server request. */
#ifndef MCP_DISPATCH_H
#define MCP_DISPATCH_H
#include "mcp_pool.h"

typedef struct {
    mcp_span id;             /* under the pool lock; borrows the request body */
    size_t out_len;
    int seen;                /* MCP_SEEN_* */
    int status;              /* existing protocol dispatch status */
} mcp_dispatch_result;

/* Run a request obtained from mcp_pool_take(). Result and body belong to the
 * slot and must survive deferral. meta may be NULL for headerless messages.
 * Finishing releases the worker reference; deferral transfers ownership. */
void mcp_dispatch(mcp_req *req, mcp_server *server, mcp_dispatch_result *result,
                  const mcp_meta *meta, mcp_span body, char *out, size_t cap, uint32_t left_ms);
#endif
