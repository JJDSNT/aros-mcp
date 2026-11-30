/* Stateless MCP 2026-07-28 request dispatch. Internal prototype, not an ABI.
 * Synchronous and single-threaded; lifecycle and cancellation are M0b. */
#ifndef MCP_SERVER_H
#define MCP_SERVER_H
#include "mcp_json.h"

#define MCP_PROTOCOL_VERSION "2026-07-28"
#define MCP_MAX_ID 256
#define MCP_MIN_OUT 1024

enum {
    MCP_E_PARSE = -32700, MCP_E_REQUEST = -32600, MCP_E_METHOD = -32601,
    MCP_E_PARAMS = -32602, MCP_E_INTERNAL = -32603,
    MCP_E_HEADER = -32020, MCP_E_VERSION = -32022
};

/* Cooperative cancellation: long handlers poll it and may stop early. */
typedef struct { int (*cancelled)(void *ctx); void *ctx; } mcp_token;

/* Writes exactly one JSON value to out and returns 0, or returns nonzero and
 * sets *error to static UTF-8 text. A lone JSON string becomes text content;
 * any other value becomes structuredContent plus its text copy. args is an object already checked against the
 * schema; a schema integer may still exceed 64 bits if it is not bounded. */
typedef int (*mcp_tool_fn)(void *user, const mcp_token *tok, const mcp_doc *args, int node,
                           mcp_writer *out, const char **error);

typedef struct {
    const char *name, *title, *description;     /* title may be NULL */
    const char *input_schema;                   /* JSON text, see mcp_schema.h */
    mcp_node *schema_nodes;                     /* caller-owned storage */
    int schema_cap;
    int read_only;
    int exposed;                                /* 0: neither listed nor callable */
    mcp_tool_fn fn;
    void *user;
    mcp_doc schema;                             /* set on registration */
} mcp_tool;

typedef struct {
    const char *name, *version, *instructions;  /* instructions may be NULL */
    mcp_tool **tools;                           /* caller-owned, registration order */
    int tool_cap, tool_count;
    mcp_node *nodes;                            /* request scratch */
    int node_cap;
} mcp_server;

/* NULL on success, else a static reason. */
const char *mcp_server_add_tool(mcp_server *s, mcp_tool *t);

/* Mirrored transport headers; p == NULL when absent. */
typedef struct { mcp_span version, method, name; } mcp_meta;

/* Handles one message and returns the HTTP status. *out_len is 0 when there is
 * no body. meta is NULL for transports without mirrored headers.
 * cap must be at least MCP_MIN_OUT. */
int mcp_server_handle(mcp_server *s, const mcp_meta *meta, const mcp_token *tok,
                      const char *body, size_t len, char *out, size_t cap, size_t *out_len);

#endif
