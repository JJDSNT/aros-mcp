/* Client side of the protocol: request building and bounded response reading.
 * No sockets, no allocation. Internal prototype. */
#ifndef MCP_CLIENT_H
#define MCP_CLIENT_H
#include "mcp_server.h"

typedef struct {
    const char *name, *version;     /* clientInfo */
    const char *host;               /* Host header, e.g. "192.168.0.2:8765" */
    const char *path;               /* "/mcp" */
    /* ISSUE-0021: the 2025-11-25 era. Requests then carry no modern _meta and no Mcp-* headers,
     * but MCP-Protocol-Version: lversion and, when the server minted one, MCP-Session-Id. */
    int legacy;
    const char *lversion;           /* the version initialize agreed */
    const char *session;            /* NULL: none */
    /* ADR 015: NULL, or a token (mcp_http_token_ok) sent on every request as
     * "Authorization: Bearer <token>", the probe and initialize included. */
    const char *bearer;
} mcp_peer;

/* Shared JSON-RPC encoding. args is an already validated JSON object or
 * absent; cursor is an already validated JSON string or absent. */
enum { MCP_MSG_REQUEST, MCP_MSG_INITIALIZE, MCP_MSG_NOTIFICATION };
size_t mcp_client_message(const mcp_peer *peer, int id, const char *method, const char *tool,
                          mcp_span args, mcp_span cursor, char *out, size_t cap, int kind);

/* initialize (2025-11-25, capabilities {}, clientInfo) and notifications/initialized. */
size_t mcp_client_initialize(const mcp_peer *peer, int id, char *out, size_t cap);
size_t mcp_client_initialized(const mcp_peer *peer, char *out, size_t cap);

/* What a modern server/discover probe says of the server (2026-07-28 Versioning): a result whose
 * supportedVersions names our version is modern, another result legacy (the handshake decides);
 * -32022 naming our version is modern; -32022 naming only 2025-11-25 is legacy; -32020 and
 * -32021 are a modern server's complaint, neither era (-1); any other error, or an HTTP 4xx
 * without a JSON-RPC answer, is legacy; anything else -1. */
enum { MCP_ERA_UNKNOWN, MCP_ERA_MODERN, MCP_ERA_LEGACY };
int mcp_client_probe(int status, int kind, const mcp_doc *d, int node);
/* A JSON-RPC error's code, or 0. */
long mcp_client_code(const mcp_doc *d, int error);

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
#define MCP_SID_MAX 128             /* a session id longer than this is refused */

#define MCP_SSE_ID_MAX 128
typedef struct {
    char cursor[MCP_SSE_ID_MAX + 1];
    char pending[MCP_SSE_ID_MAX + 1];
    unsigned long retry_ms;
    int has_pending;
} mcp_sse_resume;

/* Legacy Streamable HTTP GET. The cursor must fit the header-safe subset. */
size_t mcp_client_resume(const mcp_peer *peer, const char *cursor, char *out, size_t cap);

typedef struct {
    mcp_sse_resume *resume;          /* optional, caller-owned state for one POST stream */
    char *buf;                      /* head while it is read, then one message */
    size_t cap, len;
    mcp_node *nodes;
    int node_cap;
    int id, status, sse, framing, st;
    int stream_ended;               /* SSE ended without the matching answer */
    size_t left;                    /* bytes of the body or chunk */
    size_t line;                    /* SSE: start of the current line */
    size_t total;                   /* whole body, bounded */
    int last_cr, has_data;
    int sid_n;                      /* MCP-Session-Id: bytes in sid, -1 when invalid or too long */
    char sid[MCP_SID_MAX + 1];
} mcp_rx;

void mcp_rx_init(mcp_rx *rx, int id, char *buf, size_t cap, mcp_node *nodes, int node_cap);
/* Feeds received bytes; n == 0 means the peer closed. A 202 is DONE with no message (the answer
 * to a notification). */
int mcp_rx_feed(mcp_rx *rx, const char *p, size_t n);

enum { MCP_C_RESULT, MCP_C_ERROR, MCP_C_INVALID };
/* Headerless response decoder. Both results and errors must match id. */
int mcp_client_message_answer(const char *buf, size_t len, int id, mcp_node *nodes, int cap,
                              mcp_doc *d, int *node);
/* After DONE: MCP_C_RESULT with *node the result object, MCP_C_ERROR with
 * *node the error object, else MCP_C_INVALID. */
int mcp_rx_answer(mcp_rx *rx, mcp_doc *d, int *node);

#endif
