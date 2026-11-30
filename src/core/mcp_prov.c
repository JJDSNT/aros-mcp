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

static mcp_account *acct(const mcp_session *s) { return &s->ledger->accounts[s->account]; }

static void quarantine(mcp_session *s, const mcp_pcall *c, int in)
{
    if (in) {
        s->quarantined++;
        if (s->state != MCP_P_OPEN) acct(s)->owed++;
        acct(s)->quarantined += c->cap;
        s->ledger->quarantined += c->cap;
    } else {
        s->quarantined--;
        if (s->state != MCP_P_OPEN) acct(s)->owed--;
        acct(s)->quarantined -= c->cap;
        s->ledger->quarantined -= c->cap;
    }
}

static int all_free(const mcp_session *s)
{
    int i;
    for (i = 0; i < s->ncalls; i++)
        if (s->calls[i].state != MCP_K_FREE) return 0;
    return s->refs == 0;
}

/* Locked. The charge ends when nothing of the block is in use any more, not when
 * the session does. */
static void settle(mcp_session *s)
{
    if (!s->charged || s->state == MCP_P_OPEN || !all_free(s)) return;
    s->charged = 0;
    acct(s)->used -= s->block;
    s->ledger->used -= s->block;
}

/* Locked. What the session leaves behind for the next of its account. */
static void ending(mcp_session *s)
{
    mcp_account *a = acct(s);
    if (s->state != MCP_P_OPEN) return;
    a->owed += s->quarantined;
    a->strikes += s->failures;
    if (a->strikes > MCP_STRIKES_MAX) a->strikes = MCP_STRIKES_MAX;
}

static const char *admit(mcp_session *s)
{
    mcp_ledger *l = s->ledger;
    mcp_account *a = acct(s);
    size_t kept = 0;
    int i;
    if (a->quarantined >= a->max_quarantined) return "too much of this account is in quarantine";
    if (l->quarantined >= l->max_quarantined && a->used + s->block > a->reserved)
        return "too much of the endpoint is in quarantine";
    if (s->block > a->max || a->used > a->max - s->block) return "account is full";
    for (i = 0; i < l->count; i++)
        if (&l->accounts[i] != a && l->accounts[i].reserved > l->accounts[i].used)
            kept += l->accounts[i].reserved - l->accounts[i].used;
    if (l->used + kept + s->block > l->total) return "endpoint is full";
    return NULL;
}

static void health(mcp_session *s)
{
    if (s->quarantined >= s->max_quarantine || s->failures >= s->max_failures) s->refusing = 1;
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
        quarantine(s, c, 1);
        if (r->outcome == MCP_O_TIMEOUT) s->failures++;
        health(s);
        if (!s->nudged && (s->state == MCP_P_OPEN || s->state == MCP_P_CLOSING)) {
            s->nudged = 1;
            s->link = s->pool->nudge;
            s->pool->nudge = s;
        }
        r->effect = MCP_E_UNKNOWN;
        break;
    case MCP_K_ANSWERED:
        clear(c);
        r->effect = MCP_E_DONE;
        break;
    }
    settle(s);
}

/* Not locked: the session blocks are the endpoint's and stay; wake() only signals. */
static void told(mcp_pool *p)
{
    for (;;) {
        mcp_session *s;
        void (*wake)(void *) = NULL;
        void *ctx = NULL;
        LOCK(p);
        s = p->nudge;
        if (s) {
            p->nudge = s->link;
            s->nudged = 0;
            wake = s->wake;
            ctx = s->wake_ctx;
        }
        UNLOCK(p);
        if (!s) return;
        wake(ctx);
    }
}

const char *mcp_prov_open(mcp_session *s, mcp_pool *pool)
{
    const char *why;
    int i;
    s->pool = pool;
    LOCK(pool);
    why = s->state == MCP_P_OPEN || s->charged ? "the block is in use" : admit(s);
    if (!why) {
        s->refusing = s->unproven = 0;
        s->dirty = 1;                   /* its tools are new in the list */
        s->refs = s->lent = s->quarantined = 0;
        /* A bad past leaves one chance, not a clean record; an answer clears it. */
        s->failures = acct(s)->strikes < s->max_failures ? acct(s)->strikes : s->max_failures - 1;
        s->head = s->tail = -1;
        for (i = 0; i < s->ncalls; i++) {
            s->calls[i].s = s;
            clear(&s->calls[i]);
        }
        s->charged = 1;
        acct(s)->used += s->block;
        s->ledger->used += s->block;
        s->gen++;
        pool->detach = detach;
        pool->told = told;
        s->state = MCP_P_OPEN;
    }
    UNLOCK(pool);
    return why;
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
    settle(s);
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
    mcp_session *s = c->s;
    mcp_pool *p = s->pool;
    LOCK(p);
    clear(c);
    settle(s);
    UNLOCK(p);
}

int mcp_prov_post(mcp_pcall *c, mcp_req *r)
{
    mcp_session *s = c->s;
    mcp_pool *p = s->pool;
    void (*wake)(void *) = s->wake;
    void *ctx = s->wake_ctx;
    int ok, i = (int)(c - s->calls);
    LOCK(p);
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
    } else {
        clear(c);
        settle(s);
    }
    UNLOCK(p);
    if (ok) wake(ctx);
    return ok;
}

mcp_pcall *mcp_prov_take(mcp_session *s, uint64_t gen)
{
    mcp_pcall *c = NULL;
    LOCK(s->pool);
    if (s->state != MCP_P_UNUSED && s->gen == gen && s->head >= 0) {
        c = &s->calls[s->head];
        s->head = c->next;
        if (s->head < 0) s->tail = -1;
        c->next = -1;
        c->state = MCP_K_TAKEN;
        c->serial++;
        s->lent++;
    }
    UNLOCK(s->pool);
    return c;
}

int mcp_prov_over(mcp_session *s, uint64_t gen)
{
    int o;
    LOCK(s->pool);
    o = s->gen != gen || s->state != MCP_P_OPEN;
    UNLOCK(s->pool);
    return o;
}

int mcp_prov_wanted(mcp_pcall *c, uint64_t serial)
{
    mcp_pool *p = c->s->pool;
    int w;
    LOCK(p);
    w = c->serial == serial && c->state == MCP_K_TAKEN;
    UNLOCK(p);
    return w;
}

/* Locked. First in the queue, with the call's reference: it waited for a worker when it
 * was dispatched, and only its answer is left to write. */
static void answered(mcp_pool *p, mcp_req *r)
{
    r->state = MCP_R_QUEUED;
    r->next = p->head;
    p->head = (int)(r - p->reqs);
    if (p->tail < 0) p->tail = p->head;
}

/* A call that is out keeps its block, so c cannot have been given to anybody else. */
int mcp_prov_answer(mcp_pcall *c, uint64_t serial, size_t len, int is_error)
{

    mcp_session *s = c->s;
    mcp_pool *p = s->pool;
    int delivered = 0;
    LOCK(p);
    if (c->serial != serial) {
        /* repeated, late or of an earlier user of the slot: not due */
    } else if (c->state == MCP_K_TAKEN) {
        c->state = MCP_K_ANSWERED;
        c->len = len;
        c->is_error = (uint8_t)is_error;
        s->lent--;
        /* A success speaks for itself only: not for what is still out, of this session or
         * of those before it. */
        if (s->failures > s->quarantined) s->failures--;
        if (acct(s)->strikes > acct(s)->owed) acct(s)->strikes--;
        health(s);
        answered(p, c->req);
        delivered = 1;
    } else if (c->state == MCP_K_DETACHED) {
        s->lent--;
        quarantine(s, c, 0);
        clear(c);
        /* Coming back late gives the memory back, not the record: one chance is left. */
        if (s->quarantined == 0 && s->failures >= s->max_failures) s->failures = s->max_failures - 1;
        health(s);
        settle(s);
    }
    UNLOCK(p);
    if (delivered) p->ops.wake_workers(p->ops.ctx);
    return delivered;
}

void mcp_prov_consumed(mcp_pcall *c, mcp_req *r)
{
    mcp_session *s = c->s;
    mcp_pool *p = s->pool;
    LOCK(p);
    r->call = NULL;
    /* the effect is known from here on, unless the request ended before */
    if (r->state == MCP_R_RUNNING) r->effect = MCP_E_DONE;
    clear(c);
    settle(s);
    UNLOCK(p);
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

int mcp_prov_close(mcp_session *s, uint64_t gen)
{
    mcp_pool *p = s->pool;
    int done;
    LOCK(p);
    if (s->state == MCP_P_UNUSED || s->gen != gen) {
        UNLOCK(p);
        return 1;                       /* long over; nothing can be lent to it */
    }
    ending(s);
    if (s->state == MCP_P_OPEN) {
        s->state = MCP_P_CLOSING;
        s->dirty = 1;                   /* and gone from it */
    }
    drop_calls(s, 0);
    done = s->lent == 0;
    if (done) s->unproven = 0;
    settle(s);
    UNLOCK(p);
    p->ops.wake_owner(p->ops.ctx);
    return done;
}

void mcp_prov_gone(mcp_session *s, int ended)
{
    mcp_pool *p = s->pool;
    int i;
    LOCK(p);
    if (s->state == MCP_P_UNUSED) {
        UNLOCK(p);
        return;
    }
    ending(s);
    /* A session that closed in full has taken its leave already. */
    if (s->state == MCP_P_OPEN) s->dirty = 1;
    if (s->state == MCP_P_OPEN || s->lent) s->unproven = 1;
    s->state = MCP_P_GONE;
    if (ended) s->unproven = 0;
    drop_calls(s, 1);
    for (i = 0; i < s->ncalls && ended; i++)
        if (s->calls[i].state == MCP_K_DETACHED) {
            s->lent--;
            quarantine(s, &s->calls[i], 0);
            clear(&s->calls[i]);
        }
    settle(s);
    UNLOCK(p);
    p->ops.wake_owner(p->ops.ctx);
}

void mcp_prov_limits(mcp_session *any, int account, size_t max, size_t reserved, size_t max_quarantined)
{
    mcp_account *a = &any->ledger->accounts[account];
    LOCK(any->pool);
    a->max = max;
    a->reserved = reserved;
    a->max_quarantined = max_quarantined;
    UNLOCK(any->pool);
}

int mcp_prov_idle(mcp_session *s)
{
    int idle;
    LOCK(s->pool);
    idle = !s->charged;             /* an open session is always charged */
    UNLOCK(s->pool);
    return idle;
}

int mcp_prov_pinned(mcp_session *s)
{
    int pin;
    LOCK(s->pool);
    pin = s->charged || s->unproven;
    UNLOCK(s->pool);
    return pin;
}

void mcp_prov_signal(mcp_session *s, uint64_t gen)
{
    mcp_pool *p = s->pool;
    LOCK(p);
    if (s->state != MCP_P_UNUSED && s->gen == gen) s->dirty = 1;
    UNLOCK(p);
    p->ops.wake_owner(p->ops.ctx);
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
