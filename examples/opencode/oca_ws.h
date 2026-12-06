/* oca_ws - a minimal RFC 6455 client on the plat layer, for the OpenCode pilot's bridge only.
 *
 * Scope: one plaintext connection owned by one task; text messages; the engine's frames. It is
 * the pilot's interim transport, behind this small interface, so it can give way to the port's
 * oc_ws (libcurl, absent from the AROS SDK) or a future websocket.library (aros-websockets)
 * without touching the bridge. Not a general WebSocket library and not part of mcp.library.
 *
 * What it does: the HTTP/1.1 upgrade with a fresh random Sec-WebSocket-Key (arc4random_buf, the
 * C runtime's source; never a predictable one) and Sec-WebSocket-Accept verified; client frames
 * masked with a fresh key each; fragmented messages reassembled, control frames interleaved;
 * ping answered with pong; the close handshake; RSV bits, masked server frames, oversized control
 * frames, bad continuations and invalid UTF-8 in text fail the connection (1002, 1007); a message
 * larger than OCA_WS_MAX fails it with 1009. Every buffer is fixed, in the struct. Every wait is
 * bounded by a deadline and ends on plat_stop. */
#ifndef OCA_WS_H
#define OCA_WS_H
#include "../../src/net/plat.h"
#include <stddef.h>
#include <stdint.h>

#define OCA_WS_MAX 65536            /* largest message accepted from the peer */
#define OCA_WS_OUT 81920            /* largest frame we send, header included */

enum { OCA_WS_CLOSED, OCA_WS_OPEN, OCA_WS_CLOSING };

typedef struct {
    plat *p;
    int fd, state;
    int status;                     /* HTTP status of the upgrade answer, 0 none */
    uint16_t close_code;            /* the peer's close code, or ours when we failed it */
    int msg_op;                     /* 0 no message in progress, else 1 text or 2 binary */
    size_t rlen, mlen;
    char why[120];
    char r[OCA_WS_MAX + 16];        /* raw bytes received, frames not yet consumed */
    char m[OCA_WS_MAX + 1];         /* the message being assembled; NUL-terminated when complete */
    char o[OCA_WS_OUT];             /* one outgoing frame */
} oca_ws;

/* Connects, upgrades. path_query: "/api/...?..." (already encoded); host: the Host header;
 * auth: the Authorization header's value or NULL. 0 open; -1 failed (why; status when HTTP
 * refused the upgrade); -2 stopped (plat_stop). */
int oca_ws_connect(oca_ws *w, plat *p, uint32_t ip, uint16_t port, const char *host, const char *path_query,
                   const char *auth, long timeout_ms);
/* One text message as one frame. 0 sent; -1 failed (the connection is then closed). */
int oca_ws_send_text(oca_ws *w, const char *s, size_t n, long timeout_ms);
/* Reads what the socket has (call when readable). 0 read some or nothing yet; -1 closed or failed. */
int oca_ws_fill(oca_ws *w);
/* The next complete message from what was read: 1 and *msg, *len (valid until the next call);
 * 0 none yet; -1 the connection ended (close_code, why). Answers pings itself. */
int oca_ws_next(oca_ws *w, const char **msg, size_t *len);
/* Close handshake (code, a second at most), then the socket. Idempotent. */
void oca_ws_close(oca_ws *w, uint16_t code);

/* Exposed for the host tests. */
void oca_sha1(const unsigned char *m, size_t n, unsigned char out[20]);
size_t oca_b64(const unsigned char *in, size_t n, char *out);   /* out: 4*ceil(n/3)+1 */
int oca_utf8_ok(const char *s, size_t n);
#endif
