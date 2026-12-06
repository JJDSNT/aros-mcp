/* ARDA/1 wire protocol, the client's side (ISSUE-0018, P0): the request line and the reading of a
 * response. No sockets, no allocation, and nothing of MCP: usable by any AROS program (aros-agents
 * included) without mcp.library. Written from developer/debug/arda/host/PROTOCOL.md of the AROS
 * tree, not from ARDA's sources. Control mode's raw bodies (PUT, GET) are not read here. */
#ifndef ARDA_PROTO_H
#define ARDA_PROTO_H
#include <stddef.h>

#define ARDA_MAX_LINE 256           /* a request, without its newline (PROTOCOL.md) */

/* 1 when line may be sent as one request: 1 to 256 bytes of printable ASCII or TAB, and no CR or
 * LF, so that it cannot carry a second command. */
int arda_request_ok(const char *line);

enum { ARDA_MORE, ARDA_DONE, ARDA_BAD, ARDA_LIMIT };      /* arda_rx_feed() */
enum { ARDA_NONE, ARDA_OK_LINE, ARDA_OK_BODY, ARDA_ERR };  /* arda_rx.kind once DONE */

/* One response, read into the caller's buffer: the first line, then the body's lines, each
 * NUL-terminated, one after the other. */
typedef struct {
    char *buf;
    size_t cap, len;
    size_t line;                    /* where the line being read begins */
    int kind, code, truncated, lines, st;
    size_t text, body;              /* offsets: OK text or ERR text; the first body line */
} arda_rx;

void arda_rx_init(arda_rx *rx, char *buf, size_t cap);
/* Bytes as they come; n == 0: the peer closed. MORE until the response is whole. LIMIT: it does
 * not fit, the connection must be dropped (the stream is not in step any more). */
int arda_rx_feed(arda_rx *rx, const char *p, size_t n);
const char *arda_rx_text(const arda_rx *rx);               /* OK text or ERR text, or "" */
/* The body's lines in order: NULL past the last. */
const char *arda_rx_line(const arda_rx *rx, const char *prev);

/* The fields of a body line, in order. A first word without '=' is the record's tag ("TASK",
 * "IFACE"): told with key NULL. KEY=VALUE pairs are separated by blanks; a value in quotes is
 * given without them; words that follow a value without a '=' of their own belong to it (a value
 * with blanks). Returns how many were told. */
typedef void (*arda_field_fn)(void *ctx, const char *key, size_t klen, const char *val, size_t vlen);
int arda_fields(const char *line, arda_field_fn fn, void *ctx);

#endif
