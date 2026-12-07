/* Bounded HTTP/1.1 request head parsing and the MCP endpoint policy.
 * No sockets: the transport feeds bytes and writes back two buffers. */
#ifndef MCP_HTTP_H
#define MCP_HTTP_H
#include "mcp_server.h"

#define MCP_HTTP_MAX_HEADERS 48
#define MCP_HTTP_HEAD_MAX 256       /* response head buffer size */

typedef struct {
    const char *path;               /* exact endpoint, e.g. "/mcp" */
    const char *const *origins;     /* NULL-terminated allowlist; the endpoint's own origin is implied */
    const char *const *hosts;       /* NULL-terminated Host allowlist; required */
    size_t max_body;
    /* ADR 015: NULL, or the token every request must carry as "Authorization: Bearer <token>".
     * Checked after Host and Origin, before anything else of the request is looked at: a refused
     * request learns neither the path nor the methods, and reaches no tool. Compared in constant
     * time; never copied, logged or echoed. A valid token: mcp_http_token_ok. */
    const char *bearer;
} mcp_http_config;

typedef struct {
    mcp_span method, target, host, origin, ctype, accept, auth;
    mcp_meta meta;
    size_t content_length;
    int expect_continue;
} mcp_http_req;

/* Head length including the blank line; 0 when more bytes are needed; -1 when
 * the data can no longer be a valid head. */
long mcp_http_head_end(const char *buf, size_t len);

/* 0 when the body should be read, else the HTTP status to reject with.
 * Spans point into buf. */
int mcp_http_parse(const mcp_http_config *cfg, const char *buf, size_t head_len,
                   mcp_http_req *req);

/* ADR 015: a token the endpoint accepts: MCP_TOKEN_MIN to MCP_TOKEN_MAX characters of RFC 6750's
 * b64token (letters, digits, "-._~+/", then "=" only at the end). 1 when valid. */
#define MCP_TOKEN_MIN 16
#define MCP_TOKEN_MAX 256
int mcp_http_token_ok(const char *t);
/* 1 when the Authorization value is "Bearer " (scheme case-insensitive) and exactly the token. The
 * time taken depends on the lengths, not on where the bytes differ. */
int mcp_http_bearer_ok(const char *token, mcp_span auth);

/* Formats the response head; the connection is always closed. A 401 carries
 * WWW-Authenticate: Bearer realm="mcp". */
size_t mcp_http_head(char buf[MCP_HTTP_HEAD_MAX], int status, size_t body_len);

#endif
