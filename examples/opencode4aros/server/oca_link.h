/* oca_link - the bridge's link to the engine: the engine's client-MCP WebSocket, through the
 * OpenCode4Aros port's own oc_ws (libcurl's WebSocket, on a task of its own), compiled from the
 * port's pinned source as it is. This file is the only one in the bridge that knows the transport;
 * oca_core sees text messages in and out, nothing else.
 *
 * - Handshake key and frame masks: libcurl, from its TLS library (Curl_rand -> RAND_bytes), which
 *   on AROS seeds from the C library's getentropy() (see the README, "Entropy").
 * - Bounds: incoming messages up to max_message, at most `queue` unread (oc_ws then stops reading
 *   the socket); outgoing frames are copied, at most OC_WS_QUEUE waiting (a full queue is an error
 *   here: the bridge drops the connection rather than wait).
 * - Ownership: the message oca_link_next returns stays the link's until the next call or close.
 * - wake(ctx) runs on oc_ws's task when a message or a state change is ready: the bridge passes its
 *   plat wake_owner, so the net task sleeps until then, without polling. */
#ifndef OCA_LINK_H
#define OCA_LINK_H
#include <stddef.h>

struct oc_ws;
struct oc_ws_msg;

typedef struct {
    struct oc_ws *ws;
    struct oc_ws_msg *held;                /* the message last returned */
    int open;                       /* the handshake completed */
    long status;                    /* HTTP status of a refused handshake, 0 when none */
    char why[200];                  /* why it ended */
} oca_link;

/* Once per program, before any link: 0 ok, -1 with *why. It first asks OpenSSL for random bytes
 * (the source of curl's WebSocket key and masks) and refuses when there are none: on an AROS
 * without entropy.resource (m68k today) OpenSSL fails loudly there, while curl_global_init() was
 * seen never to return (O5.1). */
int oca_link_global(const char **why);
/* base: the engine's http://host:port; the client-MCP route with name and location is added here.
 * 0 started (the outcome arrives through wake), -1 no memory. */
int oca_link_open(oca_link *l, const char *base, const char *name, const char *dir, const char *password, const char *cafile,
                  size_t max_message, int queue, void (*wake)(void *), void *ctx);
int oca_link_send(oca_link *l, const char *text, size_t n);    /* 0 queued, -1 ended or full */
/* 1 a message (*msg, *n), 0 nothing now, -1 the link ended (why, status). Also sets open. */
int oca_link_next(oca_link *l, const char **msg, size_t *n);
void oca_link_close(oca_link *l);   /* in the net task, never from wake; joins oc_ws's task */
#endif
