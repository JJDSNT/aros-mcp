#include "mcp_dispatch.h"

typedef struct {
    mcp_req *req;
    mcp_dispatch_result *result;
    int entered;
} dispatch;

static int cancelled(void *ctx)
{
    return mcp_req_cancelled(((dispatch *)ctx)->req);
}

static int enter(void *ctx)
{
    dispatch *d = ctx;
    d->entered = mcp_req_enter(d->req);
    return d->entered;
}

static void got_id(void *ctx, mcp_span id)
{
    dispatch *d = ctx;
    mcp_pool *p = d->req->pool;
    p->ops.lock(p->ops.ctx);
    d->result->id = id;
    p->ops.unlock(p->ops.ctx);
}

static void got_era(void *ctx, int seen)
{
    dispatch *d = ctx;
    mcp_pool *p = d->req->pool;
    p->ops.lock(p->ops.ctx);
    d->result->seen = seen;
    p->ops.unlock(p->ops.ctx);
}

void mcp_dispatch(mcp_req *req, mcp_server *server, mcp_dispatch_result *result,
                  const mcp_meta *meta, mcp_span body, char *out, size_t cap, uint32_t left_ms)
{
    if (req->call) {
        result->status = server->dir->complete(server, req, result->id, result->seen == MCP_SEEN_LEGACY,
                                                out, cap, &result->out_len);
    } else {
        dispatch d = { req, result, 0 };
        mcp_token tok = { cancelled, got_id, got_era, enter, &d, req, left_ms };
        int status = mcp_server_handle(server, meta, &tok, body.p, body.n, out, cap, &result->out_len);
        if (status == MCP_DEFERRED) return;
        if (d.entered) mcp_req_leave(req->pool);
        result->status = status;
    }
    mcp_req_finish(req);
    mcp_req_release(req);
}
