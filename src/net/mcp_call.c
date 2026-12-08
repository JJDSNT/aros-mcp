#include "mcp_call.h"
#include <string.h>
#ifdef MCP_CALL_DEBUG
#include <stdio.h>
#define __SOCKET_NOLIBBASE__
#define __BSDSOCKET_NOLIBBASE__
#include <proto/socket.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#endif

typedef struct { plat *p; int fd; } sock_t;
static long io_send(void *v, const char *b, size_t n) { sock_t *s = v; return plat_send(s->p, s->fd, b, n); }
static long io_recv(void *v, char *b, size_t n) { sock_t *s = v; return plat_recv(s->p, s->fd, b, n); }

int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms)
{
    return mcp_call_tls(p, ip, port, req, len, rx, timeout_ms, NULL);
}

static int call_wire(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms,
                     const mcp_transport *tls, mcp_run *operation)
{
    uint32_t start = plat_ms(p);
    size_t sent = 0;
    int up = 0, rc = MCP_CALL_OK, st = MCP_RX_MORE;
    int opened = 0, shaking = 0;           /* the transport's slot is open; its handshake not done */
    int fd = plat_connect(p, ip, port);
    sock_t sk;

    if (!plat_fd_ok(fd)) {
        if (fd >= 0) plat_close(p, fd);
        return MCP_CALL_CONNECT;
    }
    while (rc == MCP_CALL_OK && st == MCP_RX_MORE) {
        fd_set r, w;
        char buf[1024];
        long k, left = timeout_ms - (long)(plat_ms(p) - start);
        int bits;
        if (left <= 0) {
#ifdef MCP_CALL_DEBUG
            struct sockaddr_in me;
            socklen_t ml = sizeof me;
            struct Library *SocketBase = p->sockbase;
            LONG av = -1;
            getsockname(fd, (struct sockaddr *)&me, &ml);
            IoctlSocket(fd, FIONREAD, (char *)&av);
            printf("timeout: up %d sent %lu of %lu, port %u, readable %ld, recv now %ld, rx state %d len %lu\n", up, (unsigned long)sent, (unsigned long)len,
                   ntohs(me.sin_port), (long)av, plat_recv(p, fd, (char *)&me, 1), st, (unsigned long)rx->len);
#endif
            rc = MCP_CALL_TIMEOUT;
            break;
        }
        FD_ZERO(&r);
        FD_ZERO(&w);
        if (!up) FD_SET(fd, &w);                    /* the connect */
        else if (shaking) {                         /* the handshake: the direction it waits for */
            if (tls->wants_write(tls->ctx, 0) == 1) FD_SET(fd, &w);
            else FD_SET(fd, &r);
        } else {
            FD_SET(fd, &r);
            if (sent < len) FD_SET(fd, &w);
        }
        /* Bytes the transport already decoded are read without waiting on the socket. */
        bits = opened && !shaking && tls->pending && tls->pending(tls->ctx, 0) ? 0 : plat_select(p, fd + 1, &r, &w, left);
        if (bits & PLAT_BREAK) { rc = MCP_CALL_BREAK; break; }
        if (!up) {
            if (!FD_ISSET(fd, &w)) continue;
            if (!plat_connected(p, fd)) { rc = MCP_CALL_CONNECT; break; }
            up = 1;
            if (tls) {
                mcp_tio io;
                sk.p = p;
                sk.fd = fd;
                io.send = io_send;
                io.recv = io_recv;
                io.ctx = &sk;
                if (tls->open(tls->ctx, 0, &io) != 0) { rc = MCP_CALL_TLS; break; }
                opened = shaking = 1;
            } else
                continue;                           /* the request goes on the next turn */
        }
        if (shaking) {
            int h = tls->handshake(tls->ctx, 0);
            if (h == MCP_T_FAIL) { rc = MCP_CALL_TLS; break; }
            if (h == MCP_T_DONE) shaking = 0;
            continue;
        }
        if (sent < len && (FD_ISSET(fd, &w) || opened)) {
            if (operation && !operation->sent) {
                if (!operation->permit_send(operation->permit_arg)) {
                    rc = MCP_CALL_BREAK;
                    break;
                }
                operation->sent = 1;
            }
            k = opened ? tls->send(tls->ctx, 0, req + sent, len - sent) : plat_send(p, fd, req + sent, len - sent);
            if (k == PLAT_ERROR) { rc = MCP_CALL_SEND; break; }
            if (k > 0) sent += (size_t)k;
        }
        if (FD_ISSET(fd, &r) || (opened && tls->pending && tls->pending(tls->ctx, 0))) {
            k = opened ? tls->recv(tls->ctx, 0, buf, sizeof buf) : plat_recv(p, fd, buf, sizeof buf);
            if (k == PLAT_AGAIN) continue;
            if (k < 0) { rc = MCP_CALL_CLOSED; break; }
            st = mcp_rx_feed(rx, buf, (size_t)k);
            if (k == 0 && st == MCP_RX_BAD) rc = MCP_CALL_CLOSED;
        }
    }
    if (opened) {
        if (!shaking && rc == MCP_CALL_OK) tls->shutdown(tls->ctx, 0);   /* close_notify, tried once */
        tls->close(tls->ctx, 0);            /* its memory back to the instance's arena */
    }
    plat_close(p, fd);
    if (rc != MCP_CALL_OK) return rc;
    return st == MCP_RX_DONE ? MCP_CALL_OK : st == MCP_RX_LIMIT ? MCP_CALL_LIMIT : MCP_CALL_PROTOCOL;
}

int mcp_call_tls(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms,
                 const mcp_transport *tls)
{
    return call_wire(p, ip, port, req, len, rx, timeout_ms, tls, NULL);
}

/* ---- ISSUE-0021: one run, in either era ---- */

static long left_ms(const mcp_run *r, uint32_t start) { return r->timeout - (long)(plat_ms(r->p) - start); }

/* Resume only an established legacy request, on the original origin and
 * deadline. One GET is allowed. No resubmission of the original POST. */
static int legacy_exchange(mcp_run *r, uint32_t start, size_t n, mcp_rx *rx, mcp_run *operation)
{
    mcp_sse_resume resume = {0};
    long left = left_ms(r, start);
    uint32_t ended;
    int rc;
    if (left <= 0) return MCP_CALL_TIMEOUT;
    rx->resume = &resume;
    rc = call_wire(r->p, r->ip, r->port, r->req, n, rx, left, r->tls, operation);
    rx->resume = NULL;
    if (rx->status != 200 || !rx->sse || !resume.cursor[0] ||
        (rc != MCP_CALL_CLOSED && !rx->stream_ended))
        return rc;

    n = mcp_client_resume(r->peer, resume.cursor, r->req, r->reqcap);
    if (!n) return MCP_CALL_LIMIT;

    ended = plat_ms(r->p);
    for (;;) {
        fd_set rd, wr;
        long delay = (long)resume.retry_ms - (long)(plat_ms(r->p) - ended);
        left = left_ms(r, start);
        if (left <= 0) return MCP_CALL_TIMEOUT;
        if (delay <= 0) break;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        if (plat_select(r->p, 0, &rd, &wr, delay < left ? delay : left) & PLAT_BREAK)
            return MCP_CALL_BREAK;
    }

    mcp_rx_init(rx, rx->id, rx->buf, rx->cap, rx->nodes, rx->node_cap);
    rc = call_wire(r->p, r->ip, r->port, r->req, n, rx, left, r->tls, NULL);
    /* A refusal on GET says nothing about the effect of the earlier POST.
     * Prevent the era/session fallback from treating it as a POST refusal. */
    if (rx->status != 200 || !rx->sse) {
        rx->status = 200;
        return rc == MCP_CALL_BREAK || rc == MCP_CALL_TIMEOUT || rc == MCP_CALL_LIMIT ?
               rc : MCP_CALL_CLOSED;
    }
    return rc;
}

/* One exchange; the answer read into ans. */
static int exchange(mcp_run *r, uint32_t start, size_t n, mcp_rx *rx, int id, char *buf, size_t cap,
                    mcp_node *nodes, int ncap, mcp_run *operation)
{
    long left = left_ms(r, start);
    mcp_rx_init(rx, id, buf, cap, nodes, ncap);
    if (!n) return MCP_CALL_BADARGS;
    if (left <= 0) return MCP_CALL_TIMEOUT;
    {
        int rc = id && r->era->era == MCP_ERA_LEGACY && r->era->version ?
                 legacy_exchange(r, start, n, rx, operation) :
                 call_wire(r->p, r->ip, r->port, r->req, n, rx, left, r->tls, operation);
        /* ADR 015: refused for its credentials, never read as an era's answer */
        if ((rc == MCP_CALL_OK || rc == MCP_CALL_PROTOCOL) && rx->status == 401) return MCP_CALL_AUTH;
        return rc;
    }
}

static void set_peer(mcp_run *r)
{
    r->peer->legacy = r->era->era == MCP_ERA_LEGACY;
    r->peer->lversion = r->era->version;
    r->peer->session = r->era->sid[0] ? r->era->sid : NULL;
}

static int accepted(const mcp_doc *d, int v, const char **out)
{
    static const char *const ok[] = { MCP_LEGACY_VERSION, "2025-06-18", "2025-03-26" };
    size_t i;
    for (i = 0; i < sizeof ok / sizeof *ok; i++)
        if (mcp_json_str_eq(d, v, ok[i], strlen(ok[i]))) { *out = ok[i]; return 1; }
    return 0;
}

/* The era, found if unknown; the peer set for it. */
static int ensure(mcp_run *r, uint32_t start)
{
    mcp_era *e = r->era;
    mcp_rx rx;
    int rc, kind, node = -1;
    size_t n;
    if (e->era == MCP_ERA_UNKNOWN && e->mode == MCP_ERA_MODERN) e->era = MCP_ERA_MODERN;
    if (e->era == MCP_ERA_UNKNOWN && e->mode == MCP_ERA_UNKNOWN) {      /* auto: the probe */
        r->peer->legacy = 0;
        n = mcp_client_request(r->peer, 1, "server/discover", NULL, NULL, NULL, -1, r->req, r->reqcap);
        rc = exchange(r, start, n, &rx, 1, r->ans, r->anscap, r->nodes, r->ncap, NULL);
        e->probes++;
        r->status = rx.status;
        if (rc != MCP_CALL_OK && rc != MCP_CALL_PROTOCOL) return rc;
        kind = rc == MCP_CALL_OK ? mcp_rx_answer(&rx, &r->doc, &node) : MCP_C_INVALID;
        rc = mcp_client_probe(rx.status, kind, &r->doc, node);
        e->probe_status = rx.status;
        e->probe_code = kind == MCP_C_ERROR ? mcp_client_code(&r->doc, node) : 0;
        e->why = MCP_WHY_NONE;
        if (rc < 0) return MCP_CALL_ERA;
        e->era = rc;
        if (rc == MCP_ERA_MODERN) e->why = MCP_WHY_DISCOVERED;
        else {
            e->why = kind != MCP_C_ERROR ? MCP_WHY_HTTP : e->probe_code == MCP_E_VERSION ? MCP_WHY_VERSION : MCP_WHY_ERROR;
            e->fallbacks++;
        }
    }
    if (e->era == MCP_ERA_UNKNOWN || (e->era == MCP_ERA_LEGACY && !e->version)) {   /* the handshake */
        mcp_doc d;
        r->peer->legacy = 1;
        r->peer->session = NULL;
        e->sid[0] = 0;
        e->era = MCP_ERA_UNKNOWN;
        n = mcp_client_initialize(r->peer, 1, r->req, r->reqcap);
        rc = exchange(r, start, n, &rx, 1, r->ans, r->anscap, r->nodes, r->ncap, NULL);
        e->inits++;
        r->status = rx.status;
        if (rc != MCP_CALL_OK && rc != MCP_CALL_PROTOCOL) return rc;
        if (rc != MCP_CALL_OK || mcp_rx_answer(&rx, &d, &node) != MCP_C_RESULT ||
            !accepted(&d, mcp_json_get(&d, node, "protocolVersion"), &e->version) || rx.sid_n < 0)
            return MCP_CALL_ERA;
        if (rx.sid_n > 0) memcpy(e->sid, rx.sid, (size_t)rx.sid_n + 1);
        e->era = MCP_ERA_LEGACY;
        set_peer(r);
        n = mcp_client_initialized(r->peer, r->req, r->reqcap);
        rc = exchange(r, start, n, &rx, 0, r->ans, r->anscap, r->nodes, r->ncap, NULL);
        r->status = rx.status;
        if (rc != MCP_CALL_OK) { e->era = MCP_ERA_UNKNOWN; e->version = NULL; return rc == MCP_CALL_PROTOCOL ? MCP_CALL_ERA : rc; }
        if (rx.status < 200 || rx.status > 299) { e->era = MCP_ERA_UNKNOWN; e->version = NULL; return MCP_CALL_ERA; }
    }
    if (e->mode != MCP_ERA_UNKNOWN) e->why = MCP_WHY_CONFIGURED;
    set_peer(r);
    return MCP_CALL_OK;
}

static void reset(mcp_era *e, int why, const mcp_rx *rx, long code)
{
    e->resets++;
    e->reset_why = why;
    e->reset_status = rx->status;
    e->reset_code = code;
}

/* After an exchange: is the era we hold stale? Then it is forgotten. */
static int stale(mcp_run *r, int rc, const mcp_rx *rx, int kind, const mcp_doc *d, int node)
{
    mcp_era *e = r->era;
    long code = kind == MCP_C_ERROR ? mcp_client_code(d, node) : 0;
    int is = 0;
    if (rc != MCP_CALL_OK && rc != MCP_CALL_PROTOCOL) return 0;
    if (e->era == MCP_ERA_LEGACY && e->sid[0] && rx->status == 404) {     /* the session gone: */
        e->version = NULL;                  /* initialize again, the era stays */
        e->sid[0] = 0;
        reset(e, MCP_RESET_SESSION, rx, code);
        return 1;
    }
    if (e->mode != MCP_ERA_UNKNOWN || rx->status < 400 || rx->status > 499) is = 0;
    else if (e->era == MCP_ERA_LEGACY)      /* a modern server's refusal of a legacy request */
        is = code == MCP_E_VERSION || code == -32020 || code == -32021;
    else                                    /* modern: refused as a legacy server refuses it */
        is = kind != MCP_C_ERROR || code == MCP_E_VERSION ||
             (code >= -32099 && code <= -32000 && code != -32020 && code != -32021);
    if (is) {
        reset(e, e->era == MCP_ERA_LEGACY ? MCP_RESET_MODERN_REFUSAL : MCP_RESET_LEGACY_REFUSAL, rx, code);
        e->era = MCP_ERA_UNKNOWN; e->version = NULL; e->sid[0] = 0; e->why = MCP_WHY_NONE;
    }
    return is;
}

/* The tools/list pages until the tool is found: its schema says which arguments go in headers. */
static int lookup(mcp_run *r, uint32_t start, const char *tool, const mcp_doc **schema, int *snode, int *tool_ok)
{
    size_t n = mcp_client_list(r->peer, 1, NULL, -1, r->req, r->reqcap);
    int page, rc = MCP_CALL_OK;
    for (page = 0; n && page < 64 && !*schema; page++) {
        mcp_rx lrx;
        mcp_doc ld;
        int node = -1, list, t, kind;
        rc = exchange(r, start, n, &lrx, 1, r->lst, r->lstcap, r->lnodes, r->lncap, NULL);
        r->status = lrx.status;
        kind = rc == MCP_CALL_OK ? mcp_rx_answer(&lrx, &ld, &node) : MCP_C_INVALID;
        if (stale(r, rc, &lrx, kind, &ld, node)) return MCP_CALL_STALE;
        if (rc != MCP_CALL_OK) return rc;
        if (kind != MCP_C_RESULT) break;
        r->doc = ld;
        n = mcp_client_list(r->peer, 1, &ld, node, r->req, r->reqcap);
        list = mcp_json_get(&ld, node, "tools");
        if (list >= 0 && ld.nodes[list].type == MCP_J_ARR)
            for (t = list + 1; t < ld.nodes[list].end; t = ld.nodes[t].end)
                if (mcp_json_str_eq(&ld, mcp_json_get(&ld, t, "name"), tool, strlen(tool))) {
                    *tool_ok = mcp_client_tool_ok(&ld, t);
                    *schema = &r->doc;
                    *snode = mcp_json_get(&ld, t, "inputSchema");
                }
    }
    return MCP_CALL_OK;
}

int mcp_run_call(mcp_run *r, const char *method, const char *tool, const char *args)
{
    uint32_t start = plat_ms(r->p);
    int safe = !strcmp(method, "tools/list") || !strcmp(method, "server/discover");
    int attempt, rc = MCP_CALL_OK;
    r->kind = MCP_C_INVALID;
    r->node = -1;
    r->status = 0;
    r->sent = 0;
    for (attempt = 0; attempt < 2; attempt++) {
        const mcp_doc *schema = NULL;
        int snode = -1, tool_ok = 1;
        mcp_rx rx;
        size_t n;
        rc = ensure(r, start);
        if (rc == MCP_CALL_OK && tool && !strcmp(method, "tools/call") && r->lst) {
            rc = lookup(r, start, tool, &schema, &snode, &tool_ok);
            if (rc == MCP_CALL_STALE && !attempt) continue;     /* a list changes nothing: again */
        }
        if (rc == MCP_CALL_OK && !tool_ok) rc = MCP_CALL_REJECTED;
        if (rc != MCP_CALL_OK) break;
        n = mcp_client_request(r->peer, 2, method, tool, args, schema, snode, r->req, r->reqcap);
        if (!n) { rc = MCP_CALL_BADARGS; break; }
        if (!r->permit_send) r->sent = 1;
        rc = exchange(r, start, n, &rx, 2, r->ans, r->anscap, r->nodes, r->ncap,
                      r->permit_send ? r : NULL);
        r->status = rx.status;
        if (rc == MCP_CALL_OK || rc == MCP_CALL_PROTOCOL) {
            int kind = rc == MCP_CALL_OK ? mcp_rx_answer(&rx, &r->doc, &r->node) : MCP_C_INVALID;
            if (stale(r, rc, &rx, kind, &r->doc, r->node)) {
                rc = MCP_CALL_STALE;
                r->kind = MCP_C_INVALID;
                if (safe && !attempt) { r->sent = 0; continue; }
                break;
            }
            r->kind = kind;
        }
        break;
    }
    r->elapsed = plat_ms(r->p) - start;
    return rc;
}
