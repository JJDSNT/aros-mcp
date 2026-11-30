/* Client side of the protocol: request building and bounded response reading.
 * No sockets, no allocation. Internal prototype. */
#ifndef MCP_CLIENT_H
#define MCP_CLIENT_H
#include "mcp_server.h"

typedef struct {
    const char *name, *version;     /* clientInfo */
    const char *host;               /* Host header, e.g. "192.168.0.2:8765" */
    const char *path;               /* "/mcp" */
} mcp_peer;

/* A whole HTTP request, or 0 when it does not fit or arguments are invalid.
 * tool, args and schema only matter for tools/call: args is JSON text of an
 * object (or NULL); schema, when known, is the tool's inputSchema and makes
 * the x-mcp-header parameters be mirrored. */
size_t mcp_client_request(const mcp_peer *peer, int id, const char *method,
                          const char *tool, const char *args,
                          const mcp_doc *schema, int schema_node,
                          char *out, size_t cap);

/* tools/list: the first page, or with the result of one page the next, its cursor passed
 * back as it came. 0: no more pages (or no room). last may go once this returned. */
size_t mcp_client_list(const mcp_peer *peer, int id, const mcp_doc *last, int result, char *out, size_t cap);

/* 0 when a tool of a tools/list result must be ignored (x-mcp-header rules). */
int mcp_client_tool_ok(const mcp_doc *d, int tool);

enum { MCP_RX_MORE, MCP_RX_DONE, MCP_RX_BAD, MCP_RX_LIMIT };

typedef struct {
    char *buf;                      /* head while it is read, then one message */
    size_t cap, len;
    mcp_node *nodes;
    int node_cap;
    int id, status, sse, framing, st;
    size_t left;                    /* bytes of the body or chunk */
    size_t line;                    /* SSE: start of the current line */
    size_t total;                   /* whole body, bounded */
    int last_cr, has_data;
} mcp_rx;

void mcp_rx_init(mcp_rx *rx, int id, char *buf, size_t cap, mcp_node *nodes, int node_cap);
/* Feeds received bytes; n == 0 means the peer closed. */
int mcp_rx_feed(mcp_rx *rx, const char *p, size_t n);

enum { MCP_C_RESULT, MCP_C_ERROR, MCP_C_INVALID };
/* After DONE: MCP_C_RESULT with *node the result object, MCP_C_ERROR with
 * *node the error object, else MCP_C_INVALID. */
int mcp_rx_answer(mcp_rx *rx, mcp_doc *d, int *node);

#endif
