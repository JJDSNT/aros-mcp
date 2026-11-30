/* Exhaustive interleavings of the pool, then a threaded stress (run under TSan). */
#include "../../src/core/mcp_pool.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sched.h>

static long checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; if (fails < 20) printf("FAIL %d %s [%s]\n", __LINE__, #x, trace); } } while (0)
static char trace[64];

static void nop(void *c) { (void)c; }

/* Model: every pool call is atomic, so schedules are sequences of calls.
 * Actors: owner 1, owner 2 (two requests), two workers, a canceller, stop. */
typedef struct {
    mcp_pool p;
    mcp_req r[2];
    mcp_req *own[2], *wk[2];
    int op[2], wp[2], cp, sp;           /* program counters */
    int wins[2];
} st;

enum { OWN_STEPS = 3, WK_STEPS = 3 };
static long schedules;

static int finished(const st *s)
{
    return s->op[0] == OWN_STEPS && s->op[1] == OWN_STEPS;
}

static void invariants(st *s)
{
    int i, live = 0;
    for (i = 0; i < 2; i++) {
        mcp_req *r = &s->r[i];
        int refs = 0, j;
        for (j = 0; j < 2; j++) {
            if (s->own[j] == r) refs++;
            if (s->wk[j] == r) refs++;
        }
        for (j = s->p.head; j >= 0; j = s->p.reqs[j].next) if (&s->r[j] == r) refs++;
        CHECK(r->refs == refs);
        CHECK((r->state == MCP_R_FREE) == (r->refs == 0));
        if (r->state != MCP_R_FREE) live++;
        CHECK((r->outcome != MCP_O_NONE) == (r->state == MCP_R_TERMINAL) || r->state == MCP_R_FREE);
        CHECK(s->wins[i] <= 1);
        if (r->state == MCP_R_TERMINAL) CHECK(s->wins[i] == 1);
        if (r->state == MCP_R_TERMINAL) CHECK(r->cancel == (r->outcome != MCP_O_DONE));
        CHECK(!(s->wk[0] && s->wk[0] == s->wk[1]));
    }
    CHECK(live == s->p.live);
    CHECK((s->p.head < 0) == (s->p.tail < 0));
}

/* By-value copy with the internal pointers moved along. */
static void copy(st *n, const st *s)
{
    int i;
    *n = *s;
    n->p.reqs = n->r;
    for (i = 0; i < 2; i++) {
        n->r[i].pool = &n->p;
        if (s->own[i]) n->own[i] = n->r + (s->own[i] - s->r);
        if (s->wk[i]) n->wk[i] = n->r + (s->wk[i] - s->r);
    }
}

static void explore(const st *in, int depth)
{
    st s;
    int a;
    copy(&s, in);
    invariants(&s);
    if (finished(&s)) {
        /* Drain whatever the workers still hold: the pool must end idle. */
        for (a = 0; a < 2; a++) if (s.wk[a]) { mcp_req_finish(s.wk[a]); mcp_req_release(s.wk[a]); s.wk[a] = NULL; }
        while ((s.wk[0] = mcp_pool_take(&s.p)) != NULL) { mcp_req_finish(s.wk[0]); mcp_req_release(s.wk[0]); }
        CHECK(mcp_pool_idle(&s.p));
        schedules++;
        return;
    }
#define STEP(code, ch) do { st n; copy(&n, &s); trace[depth] = ch; trace[depth + 1] = 0; code; explore(&n, depth + 1); } while (0)
    for (a = 0; a < 2; a++) {
        switch (s.op[a]) {
        case 0: STEP({ n.own[a] = mcp_pool_create(&n.p); if (n.own[a]) { n.wins[n.own[a] - n.r] = 0; if (n.p.stopping) CHECK(0); n.op[a] = 1; } else n.op[a] = OWN_STEPS; }, (char)('A' + a)); break;
        case 1: STEP({ mcp_req_submit(n.own[a]); n.op[a] = 2; }, (char)('a' + a)); break;
        case 2: STEP({ /* gives up: cancel unless terminal, then release */
                    if (mcp_req_cancel(n.own[a], MCP_O_CANCELLED)) n.wins[n.own[a] - n.r]++;
                    mcp_req_release(n.own[a]); n.own[a] = NULL; n.op[a] = OWN_STEPS; }, (char)('x' + a)); break;
        }
        switch (s.wp[a]) {
        case 0: if (s.p.head >= 0) STEP({ n.wk[a] = mcp_pool_take(&n.p); n.wp[a] = n.wk[a] ? 1 : 0; if (n.wk[a]) CHECK(n.wk[a]->state == MCP_R_RUNNING); }, (char)('1' + a)); break;
        case 1: STEP({ if (mcp_req_finish(n.wk[a])) n.wins[n.wk[a] - n.r]++; n.wp[a] = 2; }, (char)('3' + a)); break;
        case 2: STEP({ mcp_req_release(n.wk[a]); n.wk[a] = NULL; n.wp[a] = 0; }, (char)('5' + a)); break;
        }
    }
    if (s.cp == 0 && s.own[0]) STEP({ if (mcp_req_cancel(n.own[0], MCP_O_TIMEOUT)) n.wins[n.own[0] - n.r]++; n.cp = 1; }, 't');
    if (s.sp == 0) STEP({ int i; for (i = 0; i < 2; i++) if (n.r[i].state >= MCP_R_CREATED && n.r[i].state <= MCP_R_RUNNING) n.wins[i]++;
                          mcp_pool_stop(&n.p); n.sp = 1; }, 'S');
}

/* ---- threaded stress ---- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static void lk(void *c) { (void)c; pthread_mutex_lock(&mu); }
static void ul(void *c) { (void)c; pthread_mutex_unlock(&mu); }
static void wake(void *c) { (void)c; pthread_mutex_lock(&mu); pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu); }

static mcp_pool P;
static mcp_req R[4];
static int slot[4];                     /* plain memory guarded only by the protocol */
static long done, cancelled;

static void *worker(void *v)
{
    (void)v;
    for (;;) {
        mcp_req *r = mcp_pool_take(&P);
        if (!r) {
            if (mcp_pool_stopping(&P)) return NULL;
            pthread_mutex_lock(&mu);
            if (P.head < 0 && !P.stopping) pthread_cond_wait(&cv, &mu);
            pthread_mutex_unlock(&mu);
            continue;
        }
        { int k = (int)(r - R), i; for (i = 0; i < 20 && !mcp_req_cancelled(r); i++) slot[k]++; }
        mcp_req_finish(r);
        mcp_req_release(r);
    }
}

int main(void)
{
    static const mcp_pool_ops none = { nop, nop, nop, nop, NULL };
    static const mcp_pool_ops real = { lk, ul, wake, wake, NULL };
    pthread_t t[3];
    unsigned seed = 1;
    long i;
    st s;

    memset(&s, 0, sizeof s);
    mcp_pool_init(&s.p, &none, s.r, 2);
    explore(&s, 0);
    printf("%ld schedules, %ld checks, %ld failures\n", schedules, checks, fails);

    mcp_pool_init(&P, &real, R, 4);
    for (i = 0; i < 3; i++) pthread_create(&t[i], NULL, worker, NULL);
    for (i = 0; i < 30000; i++) {
        mcp_req *r = mcp_pool_create(&P);
        int o;
        if (!r) { sched_yield(); continue; }
        slot[r - R] = 0;                /* must be exclusive now */
        mcp_req_submit(r);
        seed = seed * 1103515245u + 12345u;
        if ((seed >> 16) % 3 == 0) mcp_req_cancel(r, MCP_O_CANCELLED);
        while ((o = mcp_req_outcome(r)) == MCP_O_NONE) sched_yield();
        if (o == MCP_O_DONE) { done++; CHECK(slot[r - R] == 20); }
        else cancelled++;
        mcp_req_release(r);
    }
    mcp_pool_stop(&P);
    CHECK(mcp_pool_create(&P) == NULL);
    for (i = 0; i < 3; i++) pthread_join(t[i], NULL);
    CHECK(mcp_pool_take(&P) == NULL && mcp_pool_idle(&P));
    printf("stress: %ld done, %ld cancelled, %ld failures\n", done, cancelled, fails);
    return fails != 0;
}
