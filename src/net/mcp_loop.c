#include "mcp_loop.h"
#include <string.h>

enum { C_FREE, C_READ, C_RUN, C_WRITE, C_LINGER, C_HANDSHAKE };

/* The connection's bytes, through the transport when there is one. */
static long c_recv(mcp_loop *l, mcp_conn *c, char *b, size_t n)
{
    const mcp_transport *t = l->cfg.tls;
    return t ? t->recv(t->ctx, c->slot, b, n) : plat_recv(l->p, c->fd, b, n);
}
static long c_send(mcp_loop *l, mcp_conn *c, const char *b, size_t n)
{
    const mcp_transport *t = l->cfg.tls;
    return t ? t->send(t->ctx, c->slot, b, n) : plat_send(l->p, c->fd, b, n);
}
static long io_send(void *v, const char *b, size_t n)
{
    mcp_conn *c = v;
    return plat_send(((mcp_loop *)c->loop)->p, c->fd, b, n);
}
static long io_recv(void *v, char *b, size_t n)
{
    mcp_conn *c = v;
    return plat_recv(((mcp_loop *)c->loop)->p, c->fd, b, n);
}
static void c_shutdown(mcp_loop *l, mcp_conn *c)
{
    const mcp_transport *t = l->cfg.tls;
    if (t) t->shutdown(t->ctx, c->slot);
    plat_shutdown_send(l->p, c->fd);
}

const mcp_profile mcp_profile_default = { 8, 2, 0, 4096, 16384, 16384, 512, 32768 };
/* About 24 KB in all. Enough for small tools; larger requests are refused, see above. */
const mcp_profile mcp_profile_small = { 2, 1, 0, 2048, 4096, 4096, 128, 8192 };

/* The token's context while a worker serves one request. */
typedef struct { mcp_req *r; int in; } serving;

static int is_cancelled(void *v) { return mcp_req_cancelled(((serving *)v)->r); }

static int turn(void *v)
{
    serving *s = v;
    s->in = mcp_req_enter(s->r);
    return s->in;
}

static void got_id(void *ctx, mcp_span id)
{
    mcp_req *r = ((serving *)ctx)->r;
    mcp_pool *p = r->pool;
    p->ops.lock(p->ops.ctx);
    ((mcp_job *)r->data)->id = id;
    p->ops.unlock(p->ops.ctx);
}

static void got_era(void *ctx, int seen)
{
    mcp_req *r = ((serving *)ctx)->r;
    mcp_pool *p = r->pool;
    p->ops.lock(p->ops.ctx);
    ((mcp_job *)r->data)->legacy = seen == MCP_SEEN_LEGACY;
    ((mcp_job *)r->data)->seen = seen;
    p->ops.unlock(p->ops.ctx);
}

static void worker(void *arg, int index)
{
    mcp_loop *l = arg;
    for (;;) {
        mcp_req *r = mcp_pool_take(&l->pool);
        if (r) {
            mcp_job *j = r->data;
            mcp_token tok;
            serving sv;
            sv.r = r;
            sv.in = 0;
            tok.cancelled = is_cancelled;
            tok.id = got_id;
            tok.era = got_era;
            tok.enter = turn;
            tok.ctx = &sv;
            tok.req = r;
            {
                long left = (long)(int32_t)(j->deadline - plat_ms(l->p));
                tok.left_ms = left > 0 ? (uint32_t)left : 1;
            }
            if (r->call) {
                j->status = l->server->dir->complete(&l->wserver[index], r, j->id, j->legacy,
                                                     j->out, l->prof.out, &j->out_len);
                mcp_req_finish(r);
                mcp_req_release(r);
                continue;
            }
            int st = mcp_server_handle(&l->wserver[index], &j->q.meta, &tok,
                                          j->in + j->head_len, j->q.content_length,
                                          j->out, l->prof.out, &j->out_len);
            if (st == MCP_DEFERRED) continue;   /* parked or deferred: not ours now */
            if (sv.in) mcp_req_leave(&l->pool);
            j->status = st;
            mcp_req_finish(r);
            mcp_req_release(r);     /* the job is not ours from here on */
        } else if (mcp_pool_stopping(&l->pool))
            return;
        else
            plat_worker_wait(l->p, index);
    }
}

static void drop(mcp_loop *l, mcp_conn *c)
{
    if (c->req) {
        if (mcp_req_cancel(c->req, MCP_O_CANCELLED) && c->state == C_RUN) l->n_cancelled++;
        mcp_req_release(c->req);
    }
    if (l->cfg.tls) l->cfg.tls->close(l->cfg.tls->ctx, c->slot);
    plat_close(l->p, c->fd);
    c->req = NULL;
    c->state = C_FREE;
}

static void respond(mcp_loop *l, mcp_conn *c, int status, size_t body)
{
    mcp_job *j = c->req->data;
    j->out_len = body;
    j->rhead_len = mcp_http_head(j->head, status, body);
    j->sent = 0;
    c->state = C_WRITE;
    c->deadline = plat_ms(l->p) + (uint32_t)l->cfg.write_ms;
}

static int allowed(mcp_loop *l)
{
    uint32_t now = plat_ms(l->p), dt = now - l->tokens_at;
    long max = (long)l->cfg.burst * 1000;
    if (l->cfg.rate <= 0) return 1;
    if (dt > 60000) dt = 60000;
    l->tokens_at = now;
    l->tokens += (long)dt * l->cfg.rate;
    if (l->tokens > max) l->tokens = max;
    if (l->tokens < 1000) return 0;
    l->tokens -= 1000;
    return 1;
}

/* The request ended without its answer; the worker or the provider may still
 * own the job's buffers, so this is written from the stack, once, best effort. */
static void failed(mcp_loop *l, mcp_conn *c, int status, const char *msg)
{
    mcp_pool *p = &l->pool;
    char h[MCP_HTTP_HEAD_MAX], b[MCP_MIN_OUT];
    size_t n = 0;
    mcp_span id;
    p->ops.lock(p->ops.ctx);
    id = ((mcp_job *)c->req->data)->id;
    p->ops.unlock(p->ops.ctx);
    if (id.p) mcp_server_failure(id, msg, mcp_req_effect(c->req), b, sizeof b, &n);
    c_send(l, c, h, mcp_http_head(h, status, n));
    if (n) c_send(l, c, b, n);
    c_shutdown(l, c);
    mcp_req_release(c->req);
    c->req = NULL;
    c->state = C_LINGER;
    c->deadline = plat_ms(l->p) + 1000;
}

static void reading(mcp_loop *l, mcp_conn *c)
{
    mcp_job *j = c->req->data;
    size_t want;
    long k, e;

    if (!j->head_len) {
        k = c_recv(l, c, j->in + j->in_len, l->prof.head - j->in_len);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->in_len += (size_t)k;
        e = mcp_http_head_end(j->in, j->in_len);
        if (e < 0) { respond(l, c, 400, 0); return; }
        if (e == 0) {
            if (j->in_len >= l->prof.head) respond(l, c, 431, 0);
            return;
        }
        j->head_len = (size_t)e;
        j->status = mcp_http_parse(&l->cfg.http, j->in, j->head_len, &j->q);
        if (j->status == 401) l->n_auth_refused++;
        if (j->status) { respond(l, c, j->status, 0); return; }
        if (j->q.expect_continue &&
            c_send(l, c, "HTTP/1.1 100 Continue\r\n\r\n", 25) != 25) { drop(l, c); return; }
        if (j->in_len > j->head_len + j->q.content_length) {
            respond(l, c, 400, 0);      /* pipelining is not offered */
            return;
        }
    } else {
        want = j->head_len + j->q.content_length - j->in_len;
        k = c_recv(l, c, j->in + j->in_len, want);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->in_len += (size_t)k;
    }
    if (j->in_len < j->head_len + j->q.content_length) return;
    if (!allowed(l)) { respond(l, c, 429, 0); return; }
    j->deadline = c->deadline = plat_ms(l->p) + (uint32_t)l->cfg.run_ms;    /* a worker may look at once */
    if (!mcp_req_submit(c->req)) { respond(l, c, 503, 0); return; }
    c->state = C_RUN;
}

static void writing(mcp_loop *l, mcp_conn *c)
{
    mcp_job *j = c->req->data;
    while (j->sent < j->rhead_len + j->out_len) {
        const char *p = j->sent < j->rhead_len ? j->head + j->sent : j->out + (j->sent - j->rhead_len);
        size_t n = j->sent < j->rhead_len ? j->rhead_len - j->sent : j->rhead_len + j->out_len - j->sent;
        long k = c_send(l, c, p, n);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->sent += (size_t)k;
    }
    /* Read what is left, so that closing does not reset unread answers. */
    mcp_req_cancel(c->req, MCP_O_DONE);
    mcp_req_release(c->req);
    c->req = NULL;
    c_shutdown(l, c);
    c->state = C_LINGER;
    c->deadline = plat_ms(l->p) + 1000;
}

static void discard(mcp_loop *l, mcp_conn *c)
{
    char junk[512];
    long k = c_recv(l, c, junk, sizeof junk);
    if (k == 0 || k == PLAT_ERROR) drop(l, c);
}

static void handshaking(mcp_loop *l, mcp_conn *c)
{
    int h = l->cfg.tls->handshake(l->cfg.tls->ctx, c->slot);
    if (h == MCP_T_AGAIN) return;
    if (h == MCP_T_FAIL) { l->n_handshake_failed++; drop(l, c); return; }
    l->n_handshakes++;
    if (l->cfg.tls->agreed) {
        l->cfg.tls->agreed(l->cfg.tls->ctx, c->slot, &l->tls_version, &l->tls_suite);
        if (l->tls_version && !strcmp(l->tls_version, "TLSv1.3")) l->n_tls13++;
        else if (l->tls_version && !strcmp(l->tls_version, "TLSv1.2")) l->n_tls12++;
    }
    c->state = C_READ;                  /* the read time begins now */
    c->deadline = plat_ms(l->p) + (uint32_t)l->cfg.read_ms;
}

static void accept_one(mcp_loop *l, int ls)
{
    int fd = plat_accept(l->p, ls), i, no_room = 0;
    if (fd < 0) return;
    if (l->cfg.tls) {
        int busy = 0, max = l->cfg.max_handshakes > 0 ? l->cfg.max_handshakes : l->prof.conns / 2;
        if (max < 1) max = 1;
        for (i = 0; i < l->prof.conns; i++) busy += l->conns[i].state == C_HANDSHAKE;
        if (busy >= max) {          /* closed, not answered: nothing in clear on a TLS port */
            l->n_handshake_refused++;
            plat_close(l->p, fd);
            return;
        }
    }
    for (i = 0; i < l->prof.conns && plat_fd_ok(fd); i++) {
        mcp_conn *c = &l->conns[i];
        mcp_job *j;
        if (c->state != C_FREE) continue;
        c->req = mcp_pool_create(&l->pool);
        if (!c->req) break;
        j = c->req->data;
        j->id.p = NULL;
        j->id.n = 0;
        j->legacy = 0;
        j->seen = MCP_SEEN_NONE;
        j->in_len = j->head_len = j->out_len = j->rhead_len = j->sent = 0;
        c->fd = fd;
        c->slot = i;
        c->loop = l;
        if (l->cfg.tls) {
            mcp_tio io;
            io.send = io_send;
            io.recv = io_recv;
            io.ctx = c;
            no_room = l->cfg.tls->open(l->cfg.tls->ctx, i, &io) != 0;
        }
        if (no_room) {
            mcp_req_release(c->req);
            c->req = NULL;
            break;                      /* no room for its state: refused as when full */
        }
        c->state = l->cfg.tls ? C_HANDSHAKE : C_READ;
        c->deadline = plat_ms(l->p) + (uint32_t)(l->cfg.tls && l->cfg.handshake_ms > 0 ? l->cfg.handshake_ms : l->cfg.read_ms);
        l->n_accepted++;
        return;
    }
    {
        char h[MCP_HTTP_HEAD_MAX];
        l->n_refused++;
        if (!l->cfg.tls) plat_send(l->p, fd, h, mcp_http_head(h, 503, 0));     /* best effort; not in clear on a TLS port */
        plat_close(l->p, fd);
    }
}

#define ALIGN(n) (((n) + 15) & ~(size_t)15)

size_t mcp_loop_size(const mcp_profile *p)
{
    if (p->conns < 1 || p->conns > 64 || p->workers < 1 || p->workers > PLAT_MAX_WORKERS || p->max_sync < 0 ||
        p->head < 512 || p->body < 512 || p->out < MCP_MIN_OUT || p->nodes < 32 || p->stack < 4096 ||
        p->head > 0x100000 || p->body > 0x1000000 || p->out > 0x1000000 || p->nodes > 0xFFFF)
        return 0;
    return ALIGN(sizeof(mcp_loop)) + ALIGN((size_t)p->workers * (size_t)p->nodes * sizeof(mcp_node)) +
           (size_t)p->conns * (ALIGN(sizeof(mcp_req)) + ALIGN(sizeof(mcp_job)) + ALIGN(sizeof(mcp_conn)) +
                               ALIGN(p->head + p->body) + ALIGN(p->out));
}

const char *mcp_loop_init(void *mem, size_t size, const mcp_profile *prof, const mcp_loop_config *cfg,
                          mcp_server *s, mcp_loop **out)
{
    char *m = mem;
    mcp_loop *l = mem;
    mcp_node *nodes;
    int i;

    if (!mcp_loop_size(prof)) return "invalid profile";
    if (size < mcp_loop_size(prof)) return "block too small for the profile";
    if (cfg->http.max_body > prof->body) return "max_body exceeds the profile";
    if (cfg->http.bearer && !mcp_http_token_ok(cfg->http.bearer))
        return "invalid token: 16 to 256 characters of letters, digits, -._~+/ (and = at the end)";
    if (cfg->http.bearer && !cfg->tls && !cfg->auth_plain)
        return "a token is refused over plaintext: give the endpoint TLS (or the lab switch)";
    memset(mem, 0, size);
    l->prof = *prof;
    l->cfg = *cfg;
    l->server = s;
    if (!l->cfg.http.max_body) l->cfg.http.max_body = prof->body;
    m += ALIGN(sizeof(mcp_loop));
    nodes = (mcp_node *)m;
    m += ALIGN((size_t)prof->workers * (size_t)prof->nodes * sizeof(mcp_node));
    l->reqs = (mcp_req *)m;
    m += (size_t)prof->conns * ALIGN(sizeof(mcp_req));
    l->jobs = (mcp_job *)m;
    m += (size_t)prof->conns * ALIGN(sizeof(mcp_job));
    l->conns = (mcp_conn *)m;
    m += (size_t)prof->conns * ALIGN(sizeof(mcp_conn));
    for (i = 0; i < prof->conns; i++) {
        l->jobs[i].in = m;
        m += ALIGN(prof->head + prof->body);
        l->jobs[i].out = m;
        m += ALIGN(prof->out);
        l->reqs[i].data = &l->jobs[i];
    }
    /* An endpoint that cannot say what it offers is not started. */
    if (!mcp_server_fits(s, l->jobs[0].out, prof->out)) return "discovery or tool list does not fit the answer buffer";
    l->wserver[0].nodes = nodes;
    *out = l;
    return NULL;
}

int mcp_loop_run(mcp_loop *l, plat *p, void (*ready)(void *), void *ready_arg)
{
    int ls, i;

    mcp_node *nodes = l->wserver[0].nodes;

    l->p = p;
    for (i = 0; i < l->prof.workers; i++) {
        l->wserver[i] = *l->server;
        l->wserver[i].nodes = nodes + (size_t)i * (size_t)l->prof.nodes;
        l->wserver[i].node_cap = l->prof.nodes;
    }
    l->tokens = (long)l->cfg.burst * 1000;
    l->tokens_at = plat_ms(l->p);
    mcp_pool_init(&l->pool, &p->ops, l->reqs, l->prof.conns);
    l->pool.max_sync = l->prof.max_sync ? l->prof.max_sync : l->prof.workers > 1 ? l->prof.workers - 1 : 1;
    for (i = 0; i < l->prof.conns; i++) l->reqs[i].data = &l->jobs[i];
    if (l->cfg.tls && l->cfg.tls->attach && l->cfg.tls->attach(l->cfg.tls->ctx) != 0) return -1;
    ls = plat_listen(p, l->cfg.ip, l->cfg.port);
    if (ls < 0) {
        if (l->cfg.tls && l->cfg.tls->detach) l->cfg.tls->detach(l->cfg.tls->ctx);
        return -1;
    }
    if (!plat_workers_start(p, l->prof.workers, l->prof.stack, worker, l)) {
        mcp_pool_stop(&l->pool);
        plat_workers_join(p);
        plat_close(p, ls);
        if (l->cfg.tls && l->cfg.tls->detach) l->cfg.tls->detach(l->cfg.tls->ctx);
        return -1;
    }
    if (ready) ready(ready_arg);

    for (;;) {
        fd_set r, w;
        int nfds = ls + 1, bits;
        long wait = -1;
        uint32_t now = plat_ms(l->p);

        FD_ZERO(&r);
        FD_ZERO(&w);
        FD_SET(ls, &r);
        for (i = 0; i < l->prof.conns; i++) {
            mcp_conn *c = &l->conns[i];
            long left;
            if (c->state == C_FREE) continue;
            if (l->cfg.tls && c->state != C_RUN && l->cfg.tls->pending(l->cfg.tls->ctx, i)) wait = 0;  /* decoded already */
            {
                int d = l->cfg.tls && c->state != C_RUN ? l->cfg.tls->wants_write(l->cfg.tls->ctx, i) : -1;
                if (d < 0) d = c->state == C_WRITE;
                FD_SET(c->fd, d ? &w : &r);
            }
            if (c->fd >= nfds) nfds = c->fd + 1;
            left = (long)(int32_t)(c->deadline - now);
            if (left < 0) left = 0;
            if (wait < 0 || left < wait) wait = left;
        }
        bits = plat_select(l->p, nfds, &r, &w, wait);
        if (bits & PLAT_BREAK) break;
        now = plat_ms(l->p);

        for (i = 0; i < l->prof.conns; i++) {
            mcp_conn *c = &l->conns[i];
            int go;
            if (c->state == C_FREE) continue;
            go = FD_ISSET(c->fd, &r) || FD_ISSET(c->fd, &w) ||
                    (l->cfg.tls && c->state != C_RUN && l->cfg.tls->pending(l->cfg.tls->ctx, i));
            if (c->state == C_HANDSHAKE && go) handshaking(l, c);
            else if (c->state == C_READ && go) reading(l, c);
            else if (c->state == C_LINGER && go) discard(l, c);
            else if (c->state == C_RUN) {
                mcp_job *j = c->req->data;
                int o = mcp_req_outcome(c->req);
                if (o == MCP_O_DONE) {
                    l->n_done++;
                    if (j->seen == MCP_SEEN_MODERN) l->n_modern++;
                    else if (j->seen == MCP_SEEN_LEGACY) l->n_legacy++;
                    else if (j->seen == MCP_SEEN_VERSION) l->n_version++;
                    respond(l, c, j->status, j->out_len);
                } else if (o == MCP_O_GONE) {
                    l->n_gone++;
                    failed(l, c, 503, "The provider went away");
                } else if (go)
                    discard(l, c);      /* a disconnect cancels */
            }
            if (c->state == C_WRITE) writing(l, c);
            if (c->state != C_FREE && (int32_t)(now - c->deadline) >= 0) {
                if (c->state == C_READ) respond(l, c, 408, 0);
                else if (c->state == C_HANDSHAKE) { l->n_handshake_failed++; drop(l, c); }
                else if (c->state == C_RUN && mcp_req_cancel(c->req, MCP_O_TIMEOUT)) {
                    l->n_timeout++;
                    failed(l, c, 504, "The tool did not answer in time");
                } else if (c->state != C_RUN)
                    drop(l, c);
            }
        }
        if (FD_ISSET(ls, &r)) accept_one(l, ls);
    }

    plat_close(l->p, ls);
    mcp_pool_stop(&l->pool);
    for (i = 0; i < l->prof.conns; i++)
        if (l->conns[i].state != C_FREE) drop(l, &l->conns[i]);
    /* A tool that ignores cancellation delays this; there is no safe way to
     * remove the task it runs in. */
    plat_workers_join(l->p);
    while (mcp_pool_take(&l->pool)) ;     /* drops what ended while queued */
    if (l->cfg.tls && l->cfg.tls->detach) l->cfg.tls->detach(l->cfg.tls->ctx);
    return mcp_pool_idle(&l->pool) ? 0 : -2;
}
