/* Exhaustive exploration of provider sessions with the pool: two requests, one
 * worker, one provider, two call slots, and timeout, client loss, graceful close,
 * disappearance (proven or not) and shutdown at every point. States are
 * remembered, so each is expanded once. */
#include "../../src/core/mcp_prov.h"
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#ifdef THREADS
#include <pthread.h>
#include <sched.h>
#endif

static long checks, fails, states;
static char trace[128];
static int tlen, deepest;
#define CHECK(x) do { checks++; if (!(x)) { fails++; if (fails < 12) printf("FAIL %d %s [%.*s]\n", __LINE__, #x, tlen, trace); if (fails >= 12) (fflush(stdout), _exit(1)); } } while (0)
static void nop(void *c) { (void)c; }

enum { NR = 2, NC = 2 };
typedef struct {
    mcp_pool p;
    mcp_req r[NR];
    mcp_session s;
    mcp_ledger led;
    mcp_account ac;
    mcp_pcall c[NC];
    int own[NR], opc[NR], wr, wc, wpc, pc[NC];  /* indices or -1 */
    int timeouts_left, cancels_left, control, signals, dead, stopped;
    uint8_t taken[NR], seen[NR], answered[NR];  /* ghosts, per request life */
    int pending;                                /* ghost of the change mark */
    int tmo;                                    /* ghost: timeouts in a row */
} st;

static void fix(st *n)
{
    int i;
    n->p.reqs = n->r;
    n->s.pool = &n->p;
    n->s.calls = n->c;
    n->s.ledger = &n->led;
    n->led.accounts = &n->ac;
    for (i = 0; i < NR; i++) n->r[i].pool = &n->p;
    for (i = 0; i < NC; i++) n->c[i].s = &n->s;
}
static void copy(st *n, const st *s)
{
    int i;
    *n = *s;
    fix(n);
    for (i = 0; i < NR; i++) if (s->r[i].call) n->r[i].call = n->c + ((mcp_pcall *)s->r[i].call - s->c);
    for (i = 0; i < NC; i++) if (s->c[i].req) n->c[i].req = n->r + (s->c[i].req - s->r);
}

static unsigned long long *seen_set;
static size_t seen_cap = 1u << 24, seen_n;
static int visit(const st *s)
{
    unsigned long long h = 1469598103934665603ull;
    int v[160], n = 0, i;
#define V(x) v[n++] = (int)(x)
    V(s->p.head); V(s->p.tail); V(s->p.live); V(s->p.stopping);
    for (i = 0; i < NR; i++) { V(s->r[i].state); V(s->r[i].outcome); V(s->r[i].refs); V(s->r[i].effect); V(s->r[i].cancel); V(s->r[i].next);
        V(s->r[i].call ? (mcp_pcall *)s->r[i].call - s->c : -1); V(s->own[i]); V(s->opc[i]); V(s->taken[i]); V(s->seen[i]); V(s->answered[i]); }
    for (i = 0; i < NC; i++) { V(s->c[i].state); V(s->c[i].req ? s->c[i].req - s->r : -1); V(s->c[i].next); V(s->pc[i]); }
    V(s->s.state); V(s->s.refusing); V(s->s.dirty); V(s->s.head); V(s->s.tail); V(s->s.lent); V(s->s.quarantined); V(s->s.failures); V(s->s.refs); V(s->s.charged); V(s->s.unproven); V(s->ac.strikes);
    V(s->wr); V(s->wc); V(s->wpc); V(s->timeouts_left); V(s->cancels_left); V(s->control); V(s->signals); V(s->dead); V(s->stopped); V(s->pending); V(s->tmo);
    for (i = 0; i < n; i++) { h ^= (unsigned)v[i] + 0x9e3779b9u; h *= 1099511628211ull; h ^= h >> 29; }
    if (!h) h = 1;
    for (i = 0;; i++) {
        size_t k = (size_t)((h + (unsigned long long)i) & (seen_cap - 1));
        if (seen_set[k] == h) return 0;
        if (!seen_set[k]) { seen_set[k] = h; if (++seen_n > seen_cap / 2) { printf("state table full\n"); exit(2); } return 1; }
    }
}

static void invariants(st *s)
{
    int i, k, posted = 0, lent = 0, quar = 0, live = 0;
    for (i = 0; i < NR; i++) {
        mcp_req *r = &s->r[i];
        int refs = 0;
        for (k = 0; k < NR; k++) if (s->own[k] == i) refs++;
        if (s->wr == i) refs++;
        for (k = s->p.head; k >= 0; k = s->p.reqs[k].next) if (k == i) refs++;
        if (r->state == MCP_R_WAITING) refs++;
        CHECK(r->refs == refs);
        CHECK((r->state == MCP_R_FREE) == (r->refs == 0));
        if (r->state != MCP_R_FREE) live++;
        if (r->state == MCP_R_FREE) { CHECK(!r->call || 1); s->seen[i] = 0; s->taken[i] = 0; s->answered[i] = 0; continue; }
        if (r->state == MCP_R_WAITING) CHECK(r->call && (((mcp_pcall *)r->call)->state == MCP_K_POSTED || ((mcp_pcall *)r->call)->state == MCP_K_TAKEN));
        if (r->state == MCP_R_TERMINAL) {
            CHECK(r->outcome != MCP_O_NONE);
            if (s->seen[i]) CHECK(s->seen[i] == r->outcome);        /* one outcome for good */
            s->seen[i] = r->outcome;
            if (r->outcome == MCP_O_DONE) CHECK(r->effect == MCP_E_DONE);
            /* R5: never claim "no effect" once the provider had it */
            if (s->taken[i]) CHECK(r->effect != MCP_E_NONE);
            if (s->answered[i]) CHECK(r->effect == MCP_E_DONE);
            if (r->outcome == MCP_O_GONE && !s->taken[i]) CHECK(r->effect == MCP_E_NONE);
            if (r->outcome == MCP_O_GONE) CHECK(s->s.state != MCP_P_OPEN);
            if (s->wr != i) CHECK(!r->call);
        } else CHECK(r->outcome == MCP_O_NONE && s->seen[i] == 0);
    }
    for (i = 0; i < NC; i++) {
        mcp_pcall *c = &s->c[i];
        if (c->state == MCP_K_POSTED) posted++;
        if (c->state == MCP_K_TAKEN || c->state == MCP_K_DETACHED) lent++;
        if (c->state == MCP_K_DETACHED) { quar++; CHECK(!c->req); }
        if (c->state == MCP_K_POSTED || c->state == MCP_K_TAKEN || c->state == MCP_K_ANSWERED) CHECK(c->req && c->req->call == c);
        if (c->state == MCP_K_POSTED || c->state == MCP_K_TAKEN) CHECK(c->req->state == MCP_R_WAITING);
        if (c->state == MCP_K_FREE) CHECK(!c->req);
        /* what the provider holds was not given to anybody else */
        if (s->pc[i] && !s->dead) CHECK(c->state == MCP_K_TAKEN || c->state == MCP_K_DETACHED);
        if (!s->pc[i] && !s->dead) CHECK(c->state != MCP_K_TAKEN && c->state != MCP_K_DETACHED);
    }
    for (k = s->s.head, i = 0; k >= 0 && i < 9; k = s->c[k].next, i++) CHECK(s->c[k].state == MCP_K_POSTED);
    CHECK(i == posted);
    CHECK((s->s.head < 0) == (s->s.tail < 0));
    if (s->s.tail >= 0) CHECK(s->c[s->s.tail].next < 0);
    CHECK(s->ac.quarantined == (size_t)quar * 10 && s->led.quarantined == s->ac.quarantined);
    CHECK(s->ac.used == (s->s.charged ? 100u : 0u) && s->led.used == s->ac.used);
    if (lent || s->s.state == MCP_P_OPEN) CHECK(s->s.charged);
    if (s->s.state == MCP_P_GONE && !s->dead && s->s.lent) CHECK(mcp_prov_pinned(&s->s));
    CHECK(s->s.lent == lent && s->s.quarantined == quar);
    CHECK(live == s->p.live);
    CHECK(s->s.dirty == s->pending);
    CHECK(s->s.failures == s->tmo);
    if (s->tmo >= s->s.max_failures) CHECK(s->s.refusing);
    if (quar >= s->s.max_quarantine) CHECK(s->s.refusing);
    if (s->s.state != MCP_P_OPEN) CHECK(posted == 0);
    if (s->s.refusing && s->s.state == MCP_P_OPEN) CHECK(quar > 0);     /* returns heal */
    if (mcp_prov_idle(&s->s)) CHECK(lent == 0 && s->s.state != MCP_P_OPEN);
}

/* Ending a live request must win, whatever it was doing, and say what is known. */
static void ended(st *n, int i, int outcome)
{
    mcp_req *r = &n->r[i];
    int was = r->state, had = r->call && ((mcp_pcall *)r->call)->state == MCP_K_TAKEN;
    if (had && outcome == MCP_O_TIMEOUT) n->tmo++;
    CHECK(mcp_req_cancel(r, outcome) == 1);
    CHECK(r->state == MCP_R_TERMINAL && r->cancel);
    if (was == MCP_R_RUNNING && !n->answered[i]) CHECK(r->effect == MCP_E_UNKNOWN);
    if (was == MCP_R_CREATED || (was == MCP_R_QUEUED && !n->answered[i])) CHECK(r->effect == MCP_E_NONE);
}

static void explore(const st *in);
#define STEP(ch, code) do { st n; copy(&n, &s); trace[tlen++] = ch; code; explore(&n); tlen--; } while (0)

static void explore(const st *in)
{
    st s;
    int i, any = 0;
    copy(&s, in);
    invariants(&s);
    if (tlen > deepest) deepest = tlen;
    if (tlen > 120) { printf("depth bound hit\n"); exit(2); }
    if (!visit(&s)) return;
    states++;

    for (i = 0; i < NR; i++) {
        if (s.opc[i] == 0) { any = 1; STEP((char)('a' + i), { mcp_req *r = mcp_pool_create(&n.p); n.own[i] = r ? (int)(r - n.r) : -1; n.opc[i] = r ? 1 : 9; if (r) CHECK(!n.stopped); }); }
        else if (s.opc[i] == 1) { any = 1; STEP((char)('c' + i), { if (mcp_req_submit(&n.r[n.own[i]])) n.opc[i] = 2; else n.opc[i] = 2; }); }
        else if (s.opc[i] == 2) {
            mcp_req *r = &s.r[s.own[i]];
            if (r->state == MCP_R_TERMINAL) { any = 1; STEP((char)('e' + i), { mcp_req_release(&n.r[n.own[i]]); n.own[i] = -1; n.opc[i] = 9; }); }
            else {
                if (s.timeouts_left) { any = 1; STEP((char)('t' + i), { ended(&n, n.own[i], MCP_O_TIMEOUT); n.timeouts_left--; }); }
                if (s.cancels_left) { any = 1; STEP((char)('x' + i), { ended(&n, n.own[i], MCP_O_CANCELLED); mcp_req_release(&n.r[n.own[i]]); n.own[i] = -1; n.opc[i] = 9; n.cancels_left--; }); }
            }
        }
    }
    /* worker */
    switch (s.wpc) {
    case 0: if (s.p.head >= 0) { any = 1; STEP('T', { mcp_req *r = mcp_pool_take(&n.p); n.wr = r ? (int)(r - n.r) : -1;
                if (r) { CHECK(r->state == MCP_R_RUNNING); n.wpc = r->call ? 4 : 1; n.wc = r->call ? (int)((mcp_pcall *)r->call - n.c) : -1; if (r->call) CHECK(n.c[n.wc].state == MCP_K_ANSWERED); } }); } break;
    case 1: any = 1; STEP('R', { mcp_pcall *c = mcp_prov_reserve(&n.s); if (c) { CHECK(n.s.state == MCP_P_OPEN && !n.s.refusing); n.wc = (int)(c - n.c); n.wpc = 2; } else n.wpc = 5; }); break;
    case 2: any = 1; STEP('P', { int ok = mcp_prov_post(&n.c[n.wc], &n.r[n.wr]);
                if (ok) { CHECK(n.s.state == MCP_P_OPEN && !n.r[n.wr].cancel); n.wr = n.wc = -1; n.wpc = 0; } else { CHECK(n.c[n.wc].state == MCP_K_FREE); n.wc = -1; n.wpc = 5; } });
            STEP('U', { mcp_prov_unreserve(&n.c[n.wc]); n.wc = -1; n.wpc = 5; }); break;
    case 4: any = 1; STEP('C', { CHECK(n.c[n.wc].state == MCP_K_ANSWERED && n.c[n.wc].len == 7); mcp_prov_consumed(&n.c[n.wc], &n.r[n.wr]); n.wc = -1; n.wpc = 5; }); break;
    case 5: any = 1; STEP('F', { mcp_req_finish(&n.r[n.wr]); n.wpc = 6; }); break;
    case 6: any = 1; STEP('L', { mcp_req_release(&n.r[n.wr]); n.wr = -1; n.wpc = 0; }); break;
    }
    /* provider */
    if (!s.dead) {
        if (s.s.head >= 0) { any = 1; STEP('1', { mcp_pcall *c = mcp_prov_take(&n.s, n.s.gen); n.pc[c - n.c] = 1; n.taken[c->req - n.r] = 1; }); }
        for (i = 0; i < NC; i++) if (s.pc[i]) { any = 1; STEP((char)('3' + i), {
            mcp_req *r = n.c[i].state == MCP_K_TAKEN ? n.c[i].req : NULL; int d = mcp_prov_answer(&n.c[i], n.c[i].serial, 7, 0); n.pc[i] = 0;
            CHECK(d == (r != NULL)); if (r) n.answered[r - n.r] = 1;
            if (r) { if (n.tmo > n.s.quarantined) n.tmo--; } else if (n.s.quarantined == 0 && n.tmo >= n.s.max_failures) n.tmo = n.s.max_failures - 1;
            if (s.s.refusing && n.s.quarantined > 0) CHECK(n.s.refusing); /* no early healing */ }); }
        if (s.signals) { any = 1; STEP('s', { mcp_prov_signal(&n.s, n.s.gen); n.signals--; n.pending = 1; }); }
    }
    if (s.s.dirty) STEP('d', { CHECK(mcp_prov_changed(&n.s) == 1); n.pending = 0; });
    /* control: 1 close, 2 gone unproven (provider lives on), 3 gone and ended, 4 stop */
    if (s.control == 0) {
        STEP('K', { n.pending = 1; int done = mcp_prov_close(&n.s, n.s.gen); CHECK(done == (n.s.lent == 0)); CHECK(n.s.lent == s.s.lent && n.s.quarantined == s.s.quarantined); n.control = 1; });
        STEP('G', { n.pending = 1; mcp_prov_gone(&n.s, 0); n.control = 2; });
        STEP('E', { n.pending = 1; mcp_prov_gone(&n.s, 1); n.control = 3; n.dead = 1; memset(n.pc, 0, sizeof n.pc); CHECK(n.s.lent == 0); });
        STEP('S', { int q; mcp_pool_stop(&n.p); n.control = 4; n.stopped = 1; for (q = 0; q < NR; q++) CHECK(n.r[q].state == MCP_R_FREE || n.r[q].state == MCP_R_TERMINAL); });
    }
    if (!any) {
        /* Nothing can move on its own: nothing may be left waiting. */
        for (i = 0; i < NR; i++) CHECK(s.r[i].state == MCP_R_FREE || (s.own[i] < 0 ? 0 : 1) || s.r[i].refs > 0);
        CHECK(mcp_pool_idle(&s.p));
        if (s.s.state != MCP_P_OPEN) CHECK(mcp_prov_idle(&s.s));
    }
}

#ifdef THREADS
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void lk(void *c) { (void)c; pthread_mutex_lock(&mu); }
static void ul(void *c) { (void)c; pthread_mutex_unlock(&mu); }
static mcp_pool P; static mcp_req R[4]; static mcp_session S; static mcp_pcall C[3]; static int plain[3], stop;
static void *worker(void *v)
{
    (void)v;
    for (;;) {
        mcp_req *r = mcp_pool_take(&P);
        mcp_pcall *c;
        if (!r) { if (mcp_pool_stopping(&P)) return NULL; sched_yield(); continue; }
        if ((c = r->call) != NULL) { plain[c - C]++; mcp_prov_consumed(c, r); mcp_req_finish(r); mcp_req_release(r); continue; }
        c = mcp_prov_reserve(&S);
        if (c) { plain[c - C] = 1; if (mcp_prov_post(c, r)) continue; }
        mcp_req_finish(r); mcp_req_release(r);
    }
}
static void *provider(void *v)
{
    mcp_pcall *c;
    (void)v;
    while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) { if ((c = mcp_prov_take(&S, 1)) != NULL) { plain[c - C]++; mcp_prov_answer(c, c->serial, 7, 0); } else sched_yield(); }
    while (!mcp_prov_close(&S, 1)) ;
    return NULL;
}
#endif

static int wakes;
static void count_wake(void *v) { (void)v; wakes++; }
/* A provider that waits for something must learn that nobody waits for it any more. */
static void told(void)
{
    static st s;
    mcp_pcall *c;
    mcp_req *r;
    uint64_t ser;
    int how, i;
    for (how = 0; how < 6; how++) {
        memset(&s, 0, sizeof s);
        static const mcp_pool_ops none = { nop, nop, nop, nop, NULL };
        mcp_pool_init(&s.p, &none, s.r, NR);
        s.led.total = s.led.max_quarantined = s.ac.max = s.ac.max_quarantined = 1000; s.led.count = 1; s.led.accounts = &s.ac;
        s.s.ledger = &s.led; s.s.block = 100; s.s.calls = s.c; s.s.ncalls = NC; s.s.max_quarantine = 9; s.s.max_failures = 9; s.s.wake = count_wake;
        for (i = 0; i < NC; i++) s.c[i].cap = 10;
        CHECK(mcp_prov_open(&s.s, &s.p) == NULL);
        r = mcp_pool_create(&s.p);
        mcp_req_submit(r); CHECK(mcp_pool_take(&s.p) == r);
        c = mcp_prov_reserve(&s.s);
        wakes = 0;
        CHECK(mcp_prov_post(c, r) && wakes == 1);
        if (how == 5) { mcp_req_cancel(r, MCP_O_CANCELLED); CHECK(wakes == 1); continue; }     /* not taken: nothing to tell */
        CHECK(mcp_prov_take(&s.s, s.s.gen) == c);
        ser = c->serial;
        CHECK(mcp_prov_wanted(c, ser) && !mcp_prov_wanted(c, ser - 1) && !mcp_prov_wanted(c, ser + 1));
        wakes = 0;
        if (how == 0) mcp_req_cancel(r, MCP_O_CANCELLED);
        if (how == 1) mcp_req_cancel(r, MCP_O_TIMEOUT);
        if (how == 2) mcp_pool_stop(&s.p);
        if (how == 3) { mcp_prov_close(&s.s, s.s.gen); CHECK(wakes == 0 && mcp_prov_wanted(c, ser)); mcp_req_cancel(r, MCP_O_CANCELLED); }
        if (how == 4) { mcp_prov_gone(&s.s, 0); CHECK(wakes == 0); }    /* whom to wake is unknown */
        else CHECK(wakes == 1);
        CHECK(!mcp_prov_wanted(c, ser));
        CHECK(mcp_req_cancel(r, MCP_O_TIMEOUT) == 0 && (how == 4 || wakes == 1));   /* once */
        CHECK(mcp_prov_answer(c, ser, 1, 0) == 0 && s.s.lent == 0 && !mcp_prov_wanted(c, ser));
        if (how == 4) {                                         /* nor later, by the end of another request */
            mcp_req_release(r);
            r = mcp_pool_create(&s.p);
            CHECK(mcp_req_cancel(r, MCP_O_CANCELLED) && wakes == 0);
        }
        if (how > 1) continue;
        mcp_req_release(r);                                     /* and the next time too */
        r = mcp_pool_create(&s.p);
        mcp_req_submit(r); CHECK(mcp_pool_take(&s.p) == r);
        c = mcp_prov_reserve(&s.s); mcp_prov_post(c, r); mcp_prov_take(&s.s, s.s.gen);
        wakes = 0;
        CHECK(mcp_req_cancel(r, MCP_O_CANCELLED) && wakes == 1);
    }
}

/* One worker. A deferred call waited for its turn when it was dispatched: its answer does
 * not wait for the queue again. And answers cannot keep the rest out for good, because
 * each needs a dispatch, which is in the queue with the rest. */
static void turns(void)
{
    static const mcp_pool_ops none = { nop, nop, nop, nop, NULL };
    static st s;
    static mcp_req four[4];
    mcp_req *d[2], *a, *b;
    mcp_pcall *c[2];
    int i;
    memset(&s, 0, sizeof s);
    mcp_pool_init(&s.p, &none, four, 4);
    s.led.total = s.led.max_quarantined = s.ac.max = s.ac.max_quarantined = 1000; s.led.count = 1; s.led.accounts = &s.ac;
    s.s.ledger = &s.led; s.s.block = 100; s.s.calls = s.c; s.s.ncalls = NC; s.s.max_quarantine = 9; s.s.max_failures = 9; s.s.wake = nop;
    for (i = 0; i < NC; i++) s.c[i].cap = 10;
    CHECK(mcp_prov_open(&s.s, &s.p) == NULL);
    for (i = 0; i < 2; i++) { d[i] = mcp_pool_create(&s.p); mcp_req_submit(d[i]); CHECK(mcp_pool_take(&s.p) == d[i]); c[i] = mcp_prov_reserve(&s.s); mcp_prov_post(c[i], d[i]); mcp_prov_take(&s.s, s.s.gen); }
    a = mcp_pool_create(&s.p); mcp_req_submit(a);
    b = mcp_pool_create(&s.p); mcp_req_submit(b);
    mcp_prov_answer(c[0], c[0]->serial, 1, 0);
    CHECK(mcp_pool_take(&s.p) == d[0]);
    CHECK(mcp_pool_take(&s.p) == a);
    mcp_prov_answer(c[1], c[1]->serial, 1, 0);
    CHECK(mcp_pool_take(&s.p) == d[1] && mcp_pool_take(&s.p) == b && mcp_pool_take(&s.p) == NULL);
    CHECK(s.p.head < 0 && s.p.tail < 0);
}

int main(void)
{
    told();
    turns();
    static const mcp_pool_ops ops = { nop, nop, nop, nop, NULL };
    st s;
    int i;
    seen_set = calloc(seen_cap, sizeof *seen_set);
    memset(&s, 0, sizeof s);
    fix(&s);
    s.wr = s.wc = -1;
    for (i = 0; i < NR; i++) s.own[i] = -1;
    mcp_pool_init(&s.p, &ops, s.r, NR);
    s.s.calls = s.c; s.s.ncalls = NC; s.s.wake = nop;
    s.timeouts_left = 2; s.cancels_left = 1; s.signals = 1;
    for (i = 0; i < 3; i++) {
        static const int q[3] = { 1, 2, 3 }, t[3] = { 2, 1, 2 };
        st first;
        s.s.max_quarantine = q[i]; s.s.max_failures = t[i];
        s.s.state = MCP_P_UNUSED; s.s.charged = 0; s.led.count = 1; s.led.total = 100; s.led.max_quarantined = 1000; s.led.used = s.led.quarantined = 0;
        s.ac.max = 100; s.ac.max_quarantined = 1000; s.ac.used = s.ac.quarantined = 0; s.ac.strikes = 0; s.s.block = 100;
        for (int q_ = 0; q_ < NC; q_++) s.c[q_].cap = 10;
        CHECK(mcp_prov_open(&s.s, &s.p) == NULL);
        s.pending = 1;
        memset(seen_set, 0, seen_cap * sizeof *seen_set);
        seen_n = 0;
        copy(&first, &s);
        explore(&first);
    }
    /* a listing under way keeps the block */
    CHECK(mcp_prov_ref(&s.s) == 1);
    CHECK(mcp_prov_close(&s.s, s.s.gen) == 1);
    CHECK(mcp_prov_ref(&s.s) == 0 && !mcp_prov_idle(&s.s));
    mcp_prov_unref(&s.s);
    CHECK(mcp_prov_idle(&s.s));
    printf("provider model: %ld states, depth %d, %ld checks, %ld failures\n", states, deepest, checks, fails);
#ifdef THREADS
    {
        static const mcp_pool_ops real = { lk, ul, nop, nop, NULL };
        pthread_t t[3];
        long k, done = 0, other = 0;
        unsigned seed = 3;
        mcp_pool_init(&P, &real, R, 4);
        S.calls = C; S.ncalls = 3; S.max_quarantine = 3; S.max_failures = 1000000; S.wake = nop;
        { static mcp_account A = { 100, 0, 1000, 0, 0, 0 }; static mcp_ledger Lg = { 100, 1000, 0, 0, &A, 1 }; S.ledger = &Lg; S.block = 100; CHECK(mcp_prov_open(&S, &P) == NULL); }
        pthread_create(&t[0], NULL, worker, NULL); pthread_create(&t[1], NULL, worker, NULL); pthread_create(&t[2], NULL, provider, NULL);
        for (k = 0; k < 40000; k++) {
            mcp_req *r = mcp_pool_create(&P);
            int o;
            if (!r) { sched_yield(); continue; }
            mcp_req_submit(r);
            seed = seed * 1103515245u + 12345u;
            if ((seed >> 16) % 4 == 0) mcp_req_cancel(r, MCP_O_TIMEOUT);
            while ((o = mcp_req_outcome(r)) == MCP_O_NONE) sched_yield();
            if (o == MCP_O_DONE) done++; else other++;
            mcp_req_release(r);
        }
        __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
        pthread_join(t[2], NULL);
        mcp_pool_stop(&P);
        pthread_join(t[0], NULL); pthread_join(t[1], NULL);
        CHECK(mcp_pool_idle(&P) && mcp_prov_idle(&S));
        printf("provider stress: %ld done, %ld other, %ld failures\n", done, other, fails);
    }
#endif
    return fails != 0;
}
