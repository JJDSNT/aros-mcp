#include "mcp_pool.h"

#define LOCK(p) (p)->ops.lock((p)->ops.ctx)
#define UNLOCK(p) (p)->ops.unlock((p)->ops.ctx)

void mcp_pool_init(mcp_pool *p, const mcp_pool_ops *ops, mcp_req *reqs, int count)
{
    int i;
    p->ops = *ops;
    p->reqs = reqs;
    p->count = count;
    p->head = p->tail = p->parked = p->parked_tail = -1;
    p->sync = p->max_sync = 0;
    p->live = p->stopping = 0;
    p->detach = NULL;
    p->told = NULL;
    p->nudge = NULL;
    for (i = 0; i < count; i++) {
        reqs[i].pool = p;
        reqs[i].state = MCP_R_FREE;
        reqs[i].outcome = MCP_O_NONE;
        reqs[i].refs = reqs[i].cancel = reqs[i].effect = 0;
        reqs[i].call = NULL;
        reqs[i].next = -1;
    }
}

mcp_req *mcp_pool_create(mcp_pool *p)
{
    mcp_req *r = NULL;
    int i;
    LOCK(p);
    for (i = 0; i < p->count && !p->stopping; i++)
        if (p->reqs[i].state == MCP_R_FREE) {
            r = &p->reqs[i];
            r->state = MCP_R_CREATED;
            r->outcome = MCP_O_NONE;
            r->refs = 1;
            r->cancel = r->effect = 0;
            r->call = NULL;
            r->next = -1;
            p->live++;
            break;
        }
    UNLOCK(p);
    return r;
}

/* Locked. */
static void unref(mcp_req *r)
{
    if (--r->refs == 0) {
        r->state = MCP_R_FREE;
        r->pool->live--;
    }
}

static int live(const mcp_req *r)
{
    return r->state != MCP_R_FREE && r->state != MCP_R_TERMINAL;
}

void mcp_pool_enqueue(mcp_req *r)
{
    mcp_pool *p = r->pool;
    r->state = MCP_R_QUEUED;
    r->next = -1;
    if (p->tail >= 0) p->reqs[p->tail].next = (int)(r - p->reqs);
    else p->head = (int)(r - p->reqs);
    p->tail = (int)(r - p->reqs);
}

void mcp_req_end(mcp_req *r, int outcome)
{
    int was = r->state;
    r->cancel = 1;
    r->state = MCP_R_TERMINAL;
    r->outcome = (uint8_t)outcome;
    /* A running handler may have done anything; one that has its answer did. */
    if (was != MCP_R_RUNNING) r->effect = MCP_E_NONE;
    else if (r->effect != MCP_E_DONE) r->effect = r->call ? MCP_E_DONE : MCP_E_UNKNOWN;
    if (r->call && was != MCP_R_RUNNING) r->pool->detach(r);
    if (was == MCP_R_WAITING) unref(r);         /* the call's */
}

int mcp_req_submit(mcp_req *r)
{
    mcp_pool *p = r->pool;
    int ok;
    LOCK(p);
    ok = r->state == MCP_R_CREATED;     /* stop leaves nothing CREATED */
    if (ok) {
        r->refs++;                  /* the queue's, handed to the worker */
        mcp_pool_enqueue(r);
    }
    UNLOCK(p);
    if (ok) p->ops.wake_workers(p->ops.ctx);
    return ok;
}

int mcp_req_cancel(mcp_req *r, int outcome)
{
    mcp_pool *p = r->pool;
    int won;
    LOCK(p);
    won = live(r);
    if (won) mcp_req_end(r, outcome);   /* if queued it stays linked; take() drops it */
    UNLOCK(p);
    if (won && p->nudge) p->told(p);
    return won;
}

int mcp_req_outcome(mcp_req *r)
{
    int o;
    LOCK(r->pool);
    o = r->outcome;
    UNLOCK(r->pool);
    return o;
}

int mcp_req_effect(mcp_req *r)
{
    int e;
    LOCK(r->pool);
    e = r->effect;
    UNLOCK(r->pool);
    return e;
}

void mcp_req_release(mcp_req *r)
{
    mcp_pool *p = r->pool;
    LOCK(p);
    unref(r);
    UNLOCK(p);
    p->ops.wake_owner(p->ops.ctx);
}

/* Locked. All parked requests go back to the queue, live or not; take() drops the dead.
 * All, because the one given a turn may be cancelled before it uses it. */
static void unpark(mcp_pool *p)
{
    while (p->parked >= 0) {
        mcp_req *r = &p->reqs[p->parked];
        int was = r->state;
        p->parked = r->next;
        mcp_pool_enqueue(r);
        if (was == MCP_R_TERMINAL) r->state = MCP_R_TERMINAL;
    }
    p->parked_tail = -1;
}

int mcp_req_enter(mcp_req *r)
{
    mcp_pool *p = r->pool;
    int ok;
    LOCK(p);
    ok = !p->max_sync || p->sync < p->max_sync || p->stopping;
    if (ok) p->sync++;
    else {
        /* with the worker's reference; a request that ended meanwhile waits its turn too */
        if (r->state == MCP_R_RUNNING) r->state = MCP_R_QUEUED;
        r->next = -1;
        if (p->parked_tail >= 0) p->reqs[p->parked_tail].next = (int)(r - p->reqs);
        else p->parked = (int)(r - p->reqs);
        p->parked_tail = (int)(r - p->reqs);
    }
    UNLOCK(p);
    return ok;
}

void mcp_req_leave(mcp_pool *p)
{
    LOCK(p);
    p->sync--;
    unpark(p);
    UNLOCK(p);
    p->ops.wake_workers(p->ops.ctx);
}

mcp_req *mcp_pool_take(mcp_pool *p)
{
    mcp_req *r = NULL;
    int dropped = 0;
    LOCK(p);
    while (p->head >= 0) {
        mcp_req *q = &p->reqs[p->head];
        p->head = q->next;
        if (p->head < 0) p->tail = -1;
        q->next = -1;
        if (q->state == MCP_R_QUEUED) {
            q->state = MCP_R_RUNNING;
            r = q;
            break;
        }
        unref(q);
        dropped = 1;
    }
    UNLOCK(p);
    if (dropped) p->ops.wake_owner(p->ops.ctx);
    return r;
}

int mcp_req_cancelled(void *v)
{
    mcp_req *r = v;
    int c;
    LOCK(r->pool);
    c = r->cancel;
    UNLOCK(r->pool);
    return c;
}

int mcp_req_finish(mcp_req *r)
{
    mcp_pool *p = r->pool;
    int won;
    LOCK(p);
    won = r->state == MCP_R_RUNNING;
    if (won) {
        r->state = MCP_R_TERMINAL;
        r->outcome = MCP_O_DONE;
        r->effect = MCP_E_DONE;
    }
    UNLOCK(p);
    return won;
}

void mcp_pool_stop(mcp_pool *p)
{
    int i;
    LOCK(p);
    p->stopping = 1;
    for (i = 0; i < p->count; i++) {
        if (live(&p->reqs[i])) mcp_req_end(&p->reqs[i], MCP_O_SHUTDOWN);
    }
    unpark(p);
    UNLOCK(p);
    if (p->nudge) p->told(p);
    p->ops.wake_workers(p->ops.ctx);
    p->ops.wake_owner(p->ops.ctx);
}

int mcp_pool_stopping(mcp_pool *p)
{
    int s;
    LOCK(p);
    s = p->stopping;
    UNLOCK(p);
    return s;
}

int mcp_pool_idle(mcp_pool *p)
{
    int n;
    LOCK(p);
    n = p->live;
    UNLOCK(p);
    return n == 0;
}
