/* oca_link - see oca_link.h. */
#include "oca_link.h"
#include "oc_ws.h"
#include <curl/curl.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oca_link_global(const char **why)
{
    unsigned char probe[16];
    if (RAND_bytes(probe, (int)sizeof probe) != 1) {
        *why = "no entropy source: OpenSSL cannot make random bytes, so no WebSocket key (entropy.resource missing?)";
        return -1;
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) { *why = "libcurl did not initialise"; return -1; }
    return 0;
}

int oca_link_open(oca_link *l, const char *base, const char *name, const char *dir, const char *password, const char *cafile,
                  size_t max_message, int queue, void (*wake)(void *), void *ctx)
{
    const char *query[] = { "name", name, dir && *dir ? "location[directory]" : NULL, dir, NULL };
    oc_ws_cfg cfg;
    char *url = oc_ws_url(base, "api/experimental/client-mcp", query);
    memset(l, 0, sizeof *l);
    if (!url) { snprintf(l->why, sizeof l->why, "bad engine address"); return -1; }
    memset(&cfg, 0, sizeof cfg);
    cfg.url = url;
    cfg.user = "opencode";
    cfg.password = password && *password ? password : NULL;
    cfg.cafile = cafile && *cafile ? cafile : NULL;
    cfg.queue = queue;
    cfg.max_message = max_message;
    cfg.close_normal = 1;           /* a text socket: close 1000 */
    cfg.connect_timeout_ms = 10000;
    cfg.notify = wake;
    cfg.notify_ctx = ctx;
    l->ws = oc_ws_open(&cfg);       /* copies the strings */
    free(url);
    if (!l->ws) { snprintf(l->why, sizeof l->why, "no memory for the WebSocket"); return -1; }
    return 0;
}

int oca_link_send(oca_link *l, const char *text, size_t n)
{
    return l->ws && oc_ws_send(l->ws, OC_WS_TEXT, text, n) == 0 ? 0 : -1;
}

int oca_link_next(oca_link *l, const char **msg, size_t *n)
{
    oc_ws_msg *m;
    if (l->held) { oc_ws_msg_free(l->held); l->held = NULL; }
    if (!l->ws) return -1;
    if (!l->open && oc_ws_state(l->ws) == OC_WS_OPEN) l->open = 1;
    for (;;) {
        if (!(m = oc_ws_take(l->ws))) return 0;
        if (m->kind == OC_WS_TEXT) { l->held = m; *msg = m->data; *n = m->len; return 1; }
        if (m->kind == OC_WS_BINARY) { oc_ws_msg_free(m); continue; }   /* not MCP: ignored */
        l->status = oc_ws_http_status(l->ws);
        snprintf(l->why, sizeof l->why, "%s", m->kind == OC_WS_CLOSED ? (m->len ? m->data : "closed by the engine") : m->data);
        oc_ws_msg_free(m);
        return -1;
    }
}

void oca_link_close(oca_link *l)
{
    if (l->held) { oc_ws_msg_free(l->held); l->held = NULL; }
    if (l->ws) { oc_ws_free(l->ws); l->ws = NULL; }
    l->open = 0;
}
