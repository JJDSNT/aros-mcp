#include "mcp_loop.h"
#include <string.h>

enum { C_FREE, C_READ, C_RUN, C_WRITE, C_LINGER };

static mcp_loop *L;                 /* one loop per program */

static void got_id(void *ctx, mcp_span id)
{
    mcp_req *r = ctx;
    mcp_pool *p = r->pool;
    p->ops.lock(p->ops.ctx);
    ((mcp_job *)r->data)->id = id;
    p->ops.unlock(p->ops.ctx);
}

static void worker(int index)
{
    mcp_loop *l = L;
    for (;;) {
        mcp_req *r = mcp_pool_take(&l->pool);
        if (r) {
            mcp_job *j = r->data;
            mcp_token tok;
            tok.cancelled = mcp_req_cancelled;
            tok.id = got_id;
            tok.ctx = r;
            if (r->call) {
                j->status = l->server->dir->complete(&l->wserver[index], r, j->id,
                                                     j->out, sizeof j->out, &j->out_len);
                mcp_req_finish(r);
                mcp_req_release(r);
                continue;
            }
            int st = mcp_server_handle(&l->wserver[index], &j->q.meta, &tok,
                                          j->in + j->head_len, j->q.content_length,
                                          j->out, sizeof j->out, &j->out_len);
            if (st == MCP_DEFERRED) continue;   /* r may be anywhere by now */
            j->status = st;
            mcp_req_finish(r);
            mcp_req_release(r);     /* the job is not ours from here on */
        } else if (mcp_pool_stopping(&l->pool))
            return;
        else
            plat_worker_wait(index);
    }
}

static void drop(mcp_loop *l, mcp_conn *c)
{
    if (c->req) {
        if (mcp_req_cancel(c->req, MCP_O_CANCELLED) && c->state == C_RUN) l->n_cancelled++;
        mcp_req_release(c->req);
    }
    plat_close(c->fd);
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
    c->deadline = plat_ms() + (uint32_t)l->cfg.write_ms;
}

static int allowed(mcp_loop *l)
{
    uint32_t now = plat_ms(), dt = now - l->tokens_at;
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
    plat_send(c->fd, h, mcp_http_head(h, status, n));
    if (n) plat_send(c->fd, b, n);
    plat_shutdown_send(c->fd);
    mcp_req_release(c->req);
    c->req = NULL;
    c->state = C_LINGER;
    c->deadline = plat_ms() + 1000;
}

static void reading(mcp_loop *l, mcp_conn *c)
{
    mcp_job *j = c->req->data;
    size_t want;
    long k, e;

    if (!j->head_len) {
        k = plat_recv(c->fd, j->in + j->in_len, MCP_LOOP_HEAD - j->in_len);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->in_len += (size_t)k;
        e = mcp_http_head_end(j->in, j->in_len);
        if (e < 0) { respond(l, c, 400, 0); return; }
        if (e == 0) {
            if (j->in_len >= MCP_LOOP_HEAD) respond(l, c, 431, 0);
            return;
        }
        j->head_len = (size_t)e;
        j->status = mcp_http_parse(&l->cfg.http, j->in, j->head_len, &j->q);
        if (j->status) { respond(l, c, j->status, 0); return; }
        if (j->q.expect_continue &&
            plat_send(c->fd, "HTTP/1.1 100 Continue\r\n\r\n", 25) != 25) { drop(l, c); return; }
        if (j->in_len > j->head_len + j->q.content_length) {
            respond(l, c, 400, 0);      /* pipelining is not offered */
            return;
        }
    } else {
        want = j->head_len + j->q.content_length - j->in_len;
        k = plat_recv(c->fd, j->in + j->in_len, want);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->in_len += (size_t)k;
    }
    if (j->in_len < j->head_len + j->q.content_length) return;
    if (!allowed(l)) { respond(l, c, 429, 0); return; }
    if (!mcp_req_submit(c->req)) { respond(l, c, 503, 0); return; }
    c->state = C_RUN;
    c->deadline = plat_ms() + (uint32_t)l->cfg.run_ms;
}

static void writing(mcp_loop *l, mcp_conn *c)
{
    mcp_job *j = c->req->data;
    while (j->sent < j->rhead_len + j->out_len) {
        const char *p = j->sent < j->rhead_len ? j->head + j->sent : j->out + (j->sent - j->rhead_len);
        size_t n = j->sent < j->rhead_len ? j->rhead_len - j->sent : j->rhead_len + j->out_len - j->sent;
        long k = plat_send(c->fd, p, n);
        if (k == PLAT_AGAIN) return;
        if (k <= 0) { drop(l, c); return; }
        j->sent += (size_t)k;
    }
    /* Read what is left, so that closing does not reset unread answers. */
    mcp_req_cancel(c->req, MCP_O_DONE);
    mcp_req_release(c->req);
    c->req = NULL;
    plat_shutdown_send(c->fd);
    c->state = C_LINGER;
    c->deadline = plat_ms() + 1000;
}

static void discard(mcp_loop *l, mcp_conn *c)
{
    char junk[512];
    long k = plat_recv(c->fd, junk, sizeof junk);
    if (k == 0 || k == PLAT_ERROR) drop(l, c);
}

static void accept_one(mcp_loop *l, int ls)
{
    int fd = plat_accept(ls), i;
    if (fd < 0) return;
    for (i = 0; i < MCP_LOOP_CONNS && plat_fd_ok(fd); i++) {
        mcp_conn *c = &l->conns[i];
        mcp_job *j;
        if (c->state != C_FREE) continue;
        c->req = mcp_pool_create(&l->pool);
        if (!c->req) break;
        j = c->req->data;
        j->id.p = NULL;
        j->id.n = 0;
        j->in_len = j->head_len = j->out_len = j->rhead_len = j->sent = 0;
        c->fd = fd;
        c->state = C_READ;
        c->deadline = plat_ms() + (uint32_t)l->cfg.read_ms;
        l->n_accepted++;
        return;
    }
    {
        char h[MCP_HTTP_HEAD_MAX];
        l->n_refused++;
        plat_send(fd, h, mcp_http_head(h, 503, 0));     /* best effort */
        plat_close(fd);
    }
}

int mcp_loop_run(mcp_loop *l, const mcp_loop_config *cfg, const mcp_server *s,
                 void (*ready)(void *), void *ready_arg)
{
    int ls, i;

    memset(l, 0, sizeof *l);
    L = l;
    l->cfg = *cfg;
    l->server = s;
    l->tokens = (long)cfg->burst * 1000;
    l->tokens_at = plat_ms();
    if (cfg->workers < 1 || cfg->workers > PLAT_MAX_WORKERS || cfg->http.max_body > MCP_LOOP_BODY) return -1;
    for (i = 0; i < PLAT_MAX_WORKERS; i++) {
        l->wserver[i] = *s;
        l->wserver[i].nodes = l->wnodes[i];
        l->wserver[i].node_cap = MCP_LOOP_NODES;
    }
    mcp_pool_init(&l->pool, plat_pool_ops(), l->reqs, MCP_LOOP_CONNS);
    for (i = 0; i < MCP_LOOP_CONNS; i++) l->reqs[i].data = &l->jobs[i];
    ls = plat_listen(cfg->ip, cfg->port);
    if (ls < 0) return -1;
    if (!plat_workers_start(cfg->workers, worker)) {
        mcp_pool_stop(&l->pool);
        plat_workers_join();
        plat_close(ls);
        return -1;
    }
    if (ready) ready(ready_arg);

    for (;;) {
        fd_set r, w;
        int nfds = ls + 1, bits;
        long wait = -1;
        uint32_t now = plat_ms();

        FD_ZERO(&r);
        FD_ZERO(&w);
        FD_SET(ls, &r);
        for (i = 0; i < MCP_LOOP_CONNS; i++) {
            mcp_conn *c = &l->conns[i];
            long left;
            if (c->state == C_FREE) continue;
            if (c->state == C_WRITE) FD_SET(c->fd, &w);
            else FD_SET(c->fd, &r);
            if (c->fd >= nfds) nfds = c->fd + 1;
            left = (long)(int32_t)(c->deadline - now);
            if (left < 0) left = 0;
            if (wait < 0 || left < wait) wait = left;
        }
        bits = plat_select(nfds, &r, &w, wait);
        if (bits & PLAT_BREAK) break;
        now = plat_ms();

        for (i = 0; i < MCP_LOOP_CONNS; i++) {
            mcp_conn *c = &l->conns[i];
            if (c->state == C_FREE) continue;
            if (c->state == C_READ && FD_ISSET(c->fd, &r)) reading(l, c);
            else if (c->state == C_LINGER && FD_ISSET(c->fd, &r)) discard(l, c);
            else if (c->state == C_RUN) {
                mcp_job *j = c->req->data;
                int o = mcp_req_outcome(c->req);
                if (o == MCP_O_DONE) {
                    l->n_done++;
                    respond(l, c, j->status, j->out_len);
                } else if (o == MCP_O_GONE) {
                    l->n_gone++;
                    failed(l, c, 503, "The provider went away");
                } else if (FD_ISSET(c->fd, &r))
                    discard(l, c);      /* a disconnect cancels */
            }
            if (c->state == C_WRITE) writing(l, c);
            if (c->state != C_FREE && (int32_t)(now - c->deadline) >= 0) {
                if (c->state == C_READ) respond(l, c, 408, 0);
                else if (c->state == C_RUN && mcp_req_cancel(c->req, MCP_O_TIMEOUT)) {
                    l->n_timeout++;
                    failed(l, c, 504, "The tool did not answer in time");
                } else if (c->state != C_RUN)
                    drop(l, c);
            }
        }
        if (FD_ISSET(ls, &r)) accept_one(l, ls);
    }

    plat_close(ls);
    mcp_pool_stop(&l->pool);
    for (i = 0; i < MCP_LOOP_CONNS; i++)
        if (l->conns[i].state != C_FREE) drop(l, &l->conns[i]);
    /* A tool that ignores cancellation delays this; there is no safe way to
     * remove the task it runs in. */
    plat_workers_join();
    while (mcp_pool_take(&l->pool)) ;
    return mcp_pool_idle(&l->pool) ? 0 : -2;
}
