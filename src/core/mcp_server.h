/* Stateless MCP request dispatch, dual-era (ISSUE-0021): 2026-07-28 (modern, per-request _meta)
 * and 2025-11-25 (legacy, initialize). One dispatcher: the era is decided per request and only the
 * few places that differ branch on it. The legacy era stays stateless too: no session is minted,
 * so a legacy request is served on its own, without proof of a prior initialize.
 * Internal prototype, not an ABI. Synchronous and single-threaded; lifecycle and cancellation
 * are M0b. */
#ifndef MCP_SERVER_H
#define MCP_SERVER_H
#include "mcp_json.h"

#define MCP_PROTOCOL_VERSION "2026-07-28"
#define MCP_LEGACY_VERSION "2025-11-25"     /* the handshake revision served, unless no_legacy */
#define MCP_MAX_ID 256
#define MCP_MIN_OUT 1024

enum {
    MCP_E_PARSE = -32700, MCP_E_REQUEST = -32600, MCP_E_METHOD = -32601,
    MCP_E_PARAMS = -32602, MCP_E_INTERNAL = -32603,
    MCP_E_HEADER = -32020, MCP_E_VERSION = -32022
};

/* Cooperative cancellation: long handlers poll it and may stop early. */
typedef struct {
    int (*cancelled)(void *ctx);
    void (*id)(void *ctx, mcp_span id);         /* optional: told the request's id */
    void (*era)(void *ctx, int seen);           /* optional: MCP_SEEN_*, once the era is decided */
    int (*enter)(void *ctx);                    /* optional: 0, no turn for a plain tool now */
    void *ctx;
    void *req;                                  /* for deferral, opaque here */
    uint32_t left_ms;                           /* the caller still waits this long; 0: not known */
} mcp_token;

/* What the server made of a request's era, told once through mcp_token.era (ISSUE-0021
 * observability): LEGACY, served as 2025-11-25; MODERN, its _meta version is the one served;
 * VERSION, refused for its version: an unsupported one, or a legacy request (initialize, no or a
 * legacy MCP-Protocol-Version) to a server without the legacy era. A request that fails before
 * (not JSON, no id: a notification) is told nothing. Provisional, internal. */
enum { MCP_SEEN_NONE, MCP_SEEN_LEGACY, MCP_SEEN_MODERN, MCP_SEEN_VERSION };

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
    int destructive;                            /* not read-only: may it destroy? (destructiveHint) */
} mcp_tool;

struct mcp_server;

/* Tools that come and go (mcp_host.c). NULL in a server of plain callbacks,
 * which then links none of it. hold keeps what was found until drop(). */
typedef struct {
    const mcp_tool *(*find)(void *ctx, const mcp_doc *d, int name, void **hold);
    /* Writes one page of tools from the cursor (node -1: the first page). more: the next
     * cursor, or empty. 0: not a cursor. */
    int (*list)(void *ctx, const mcp_doc *d, int cursor, mcp_writer *w, char more[16]);
    void (*drop)(void *ctx, void *hold);
    /* 1: deferred, the caller must not touch the request again */
    int (*defer)(void *ctx, void *hold, const mcp_tool *t, mcp_span args, const mcp_token *tok);
    int (*complete)(struct mcp_server *s, void *req, mcp_span id, int legacy, char *out, size_t cap, size_t *out_len);
    void *ctx;
} mcp_dir;

#define MCP_DEFERRED 0          /* instead of an HTTP status: the request is not the caller's now */

typedef struct mcp_server {
    const char *name, *version, *instructions;  /* instructions may be NULL */
    mcp_tool **tools;                           /* caller-owned, registration order */
    int tool_cap, tool_count;
    mcp_node *nodes;                            /* request scratch */
    int node_cap;
    const mcp_dir *dir;                         /* optional */
    int no_legacy;                              /* 1: modern only (initialize refused, as before) */
} mcp_server;

/* NULL on success, else a static reason. */
const char *mcp_tool_check(mcp_tool *t);        /* parses the schema into t */
const char *mcp_server_add_tool(mcp_server *s, mcp_tool *t);

/* For mcp_host.c: the entry of t in a list. */
void mcp_server_list_tool(mcp_writer *w, const mcp_tool *t);

/* Mirrored transport headers; p == NULL when absent. */
typedef struct { mcp_span version, method, name; } mcp_meta;

/* Answers a deferred tools/call: answer is one JSON value, or UTF-8 text when
 * is_error. id and era as told through the token. */
int mcp_server_complete(mcp_server *s, mcp_span id, int legacy, mcp_span answer, int is_error,
                        char *out, size_t cap, size_t *out_len);

/* A request that ended without its tool's result: JSON-RPC error whose data says
 * what is known of the effect (0 none, 1 unknown, 2 happened). cap >= MCP_MIN_OUT. */
int mcp_server_failure(mcp_span id, const char *msg, int effect, char *out, size_t cap, size_t *out_len);

/* Do discovery and the tool list fit cap bytes, with the longest id? */
int mcp_server_fits(mcp_server *s, char *out, size_t cap);

/* Handles one message and returns the HTTP status, or MCP_DEFERRED. *out_len is 0 when there is
 * no body. meta is NULL for transports without mirrored headers.
 * cap must be at least MCP_MIN_OUT. */
int mcp_server_handle(mcp_server *s, const mcp_meta *meta, const mcp_token *tok,
                      const char *body, size_t len, char *out, size_t cap, size_t *out_len);

#endif
