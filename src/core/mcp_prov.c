#include "mcp_prov.h"

#define LOCK(p) (p)->ops.lock((p)->ops.ctx)
#define UNLOCK(p) (p)->ops.unlock((p)->ops.ctx)

static void clear(mcp_pcall *c)
{
    c->state = MCP_K_FREE;
    c->req = NULL;
    c->next = -1;
    c->len = 0;
}

static void unlink_call(mcp_session *s, mcp_pcall *c)
{
    int i = (int)(c - s->calls), prev = -1, k = s->head;
    while (k >= 0 && k != i) {
        prev = k;
        k = s->calls[k].next;
    }
    if (k < 0) return;
    if (prev < 0) s->head = c->next;
    else s->calls[prev].next = c->next;
    if (s->tail == i) s->tail = prev;
}

static void health(mcp_session *s)
{
    if (s->quarantined >= s->max_quarantine || s->timeouts >= s->max_timeouts) s->refusing = 1;
    else if (s->quarantined == 0) s->refusing = 0;
}

/* Locked. The request ended first; what becomes of its call. */
static void detach(mcp_req *r)
{
    mcp_pcall *c = r->call;
    mcp_session *s = c->s;
    r->call = NULL;
    switch (c->state) {
    case MCP_K_POSTED:
        unlink_call(s, c);
        clear(c);
        r->effect = MCP_E_NONE;
        break;
    case MCP_K_TAKEN:
        c->state = MCP_K_DETACHED;
        c->req = NULL;
        s->quarantined++;
        if (r->outcome == MCP_O_TIMEOUT) s->timeouts++;
        health(s);
        r->effect = MCP_E_UNKNOWN;
        break;
    case MCP_K_ANSWERED:
        clear(c);
        r->effect = MCP_E_DONE;
        break;
    }
}

void mcp_prov_open(mcp_session *s, mcp_pool *pool)
{
    int i;
    s->pool = pool;
    s->refusing = s->dirty = 0;
    s->refs = s->lent = s->quarantined = s->timeouts = 0;
    s->head = s->tail = -1;
    for (i = 0; i < s->ncalls; i++) {
        s->calls[i].s = s;
        clear(&s->calls[i]);
    }
    LOCK(pool);
    pool->detach = detach;
    s->state = MCP_P_OPEN;
    UNLOCK(pool);
}

int mcp_prov_ref(mcp_session *s)
{
    int ok;
    LOCK(s->pool);
    ok = s->state == MCP_P_OPEN;
    if (ok) s->refs++;
    UNLOCK(s->pool);
    return ok;
}

void mcp_prov_unref(mcp_session *s)
{
    LOCK(s->pool);
    s->refs--;
    UNLOCK(s->pool);
}

mcp_pcall *mcp_prov_reserve(mcp_session *s)
{
    mcp_pcall *c = NULL;
    int i;
    LOCK(s->pool);
    for (i = 0; i < s->ncalls && s->state == MCP_P_OPEN && !s->refusing; i++)
        if (s->calls[i].state == MCP_K_FREE) {
            c = &s->calls[i];
            c->state = MCP_K_RESERVED;
            break;
        }
    UNLOCK(s->pool);
    return c;
}

void mcp_prov_unreserve(mcp_pcall *c)
{
    LOCK(c->s->pool);
    clear(c);
    UNLOCK(c->s->pool);
}

int mcp_prov_post(mcp_pcall *c, mcp_req *r)
{
    mcp_session *s = c->s;
    int ok, i = (int)(c - s->calls);
    LOCK(s->pool);
    ok = s->state == MCP_P_OPEN && r->state == MCP_R_RUNNING;
    if (ok) {
        c->state = MCP_K_POSTED;
        c->req = r;
        c->next = -1;
        if (s->tail >= 0) s->calls[s->tail].next = i;
        else s->head = i;
        s->tail = i;
        r->call = c;
        r->state = MCP_R_WAITING;       /* the worker's reference is the call's now */
    } else
        clear(c);
    UNLOCK(s->pool);
    if (ok) s->wake(s->wake_ctx);
    return ok;
}

mcp_pcall *mcp_prov_take(mcp_session *s)
{
    mcp_pcall *c = NULL;
    LOCK(s->pool);
    if (s->head >= 0) {
        c = &s->calls[s->head];
        s->head = c->next;
        if (s->head < 0) s->tail = -1;
        c->next = -1;
        c->state = MCP_K_TAKEN;
        s->lent++;
    }
    UNLOCK(s->pool);
    return c;
}

int mcp_prov_answer(mcp_pcall *c, size_t len, int is_error)
{
    mcp_session *s = c->s;
    int delivered = 0;
    LOCK(s->pool);
    if (c->state == MCP_K_TAKEN) {
        c->state = MCP_K_ANSWERED;
        c->len = len;
        c->is_error = (uint8_t)is_error;
        s->lent--;
        s->timeouts = 0;
        health(s);
        mcp_pool_enqueue(c->req);       /* with the call's reference */
        delivered = 1;
    } else if (c->state == MCP_K_DETACHED) {
        s->lent--;
        s->quarantined--;
        clear(c);
        if (s->quarantined == 0) s->timeouts = 0;
        health(s);
    }
    UNLOCK(s->pool);
    if (delivered) s->pool->ops.wake_workers(s->pool->ops.ctx);
    return delivered;
}

void mcp_prov_consumed(mcp_pcall *c, mcp_req *r)
{
    LOCK(c->s->pool);
    r->call = NULL;
    /* the effect is known from here on, unless the request ended before */
    if (r->state == MCP_R_RUNNING) r->effect = MCP_E_DONE;
    clear(c);
    UNLOCK(c->s->pool);
}

/* Locked. Ends every attached call the provider has not answered. */
static void drop_calls(mcp_session *s, int taken_too)
{
    int i;
    for (i = 0; i < s->ncalls; i++) {
        mcp_pcall *c = &s->calls[i];
        if (c->state == MCP_K_POSTED || (taken_too && c->state == MCP_K_TAKEN))
            mcp_req_end(c->req, MCP_O_GONE);
    }
}

int mcp_prov_close(mcp_session *s)
{
    int done;
    LOCK(s->pool);
    if (s->state == MCP_P_OPEN) s->state = MCP_P_CLOSING;
    drop_calls(s, 0);
    done = s->lent == 0;
    UNLOCK(s->pool);
    s->pool->ops.wake_owner(s->pool->ops.ctx);
    return done;
}

void mcp_prov_gone(mcp_session *s, int ended)
{
    int i;
    LOCK(s->pool);
    s->state = MCP_P_GONE;
    drop_calls(s, 1);
    for (i = 0; i < s->ncalls && ended; i++)
        if (s->calls[i].state == MCP_K_DETACHED) {
            s->lent--;
            s->quarantined--;
            clear(&s->calls[i]);
        }
    UNLOCK(s->pool);
    s->pool->ops.wake_owner(s->pool->ops.ctx);
}

int mcp_prov_idle(mcp_session *s)
{
    int i, idle;
    LOCK(s->pool);
    idle = s->state != MCP_P_OPEN && s->refs == 0;
    for (i = 0; i < s->ncalls; i++)
        if (s->calls[i].state != MCP_K_FREE) idle = 0;
    UNLOCK(s->pool);
    return idle;
}

void mcp_prov_signal(mcp_session *s)
{
    LOCK(s->pool);
    s->dirty = 1;
    UNLOCK(s->pool);
    s->pool->ops.wake_owner(s->pool->ops.ctx);
}

int mcp_prov_changed(mcp_session *s)
{
    int d;
    LOCK(s->pool);
    d = s->dirty;
    s->dirty = 0;
    UNLOCK(s->pool);
    return d;
}
