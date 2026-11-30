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
} mcp_http_config;

typedef struct {
    mcp_span method, target, host, origin, ctype, accept;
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

/* Formats the response head; the connection is always closed. */
size_t mcp_http_head(char buf[MCP_HTTP_HEAD_MAX], int status, size_t body_len);

#endif
