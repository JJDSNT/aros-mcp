/* Cumulative limits, exhaustively. Two blocks for strangers (one common account)
 * and one for a known provider with a reserve. Strangers open again and again,
 * exhaust, hang, vanish (proven or not), answer late or call in after their time;
 * the endpoint may stop at any point. At every state, on a copy: the known provider
 * is served, and can come back after leaving. */
#include "../../src/core/mcp_prov.h"
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

static long checks, fails, states;
static char trace[256];
static int tlen;
#define CHECK(x) do { checks++; if (!(x)) { fails++; if (fails < 12) printf("FAIL %d %s [%.*s]\n", __LINE__, #x, tlen, trace); if (fails >= 12) (fflush(stdout), _exit(1)); } } while (0)
static void nop(void *c) { (void)c; }

enum { NS = 4, NC = 2, NR = 4, KNOWN = 3, BLOCK = 100, CAP = 10, NH = 4 };
static int strangers;          /* blocks in use in this configuration */
typedef struct {
    mcp_pool p;
    mcp_req r[NR];
    mcp_session s[NS];
    mcp_pcall c[NS][NC];
    mcp_ledger l;
    mcp_account a[2];
    int own[NR];                /* request attached to whom, -1 free */
    /* what former and present providers still hold: block, call, gen; dead ones hold nothing */
    int hold_s[NH], hold_c[NH];
    uint64_t hold_g[NH], hold_n[NH];        /* generation and serial of what is held */
    uint64_t live[3];           /* gen of a declared-gone stranger that may still call in, per block */
    int fail[NS];               /* ghost: failures of the present session */
    uint64_t last[NS][NC];      /* ghost: serial of the last taking of each slot */
    int opens, hangs, stopped, calls_left, past;      /* past: ghost of the strangers' strikes */
} st;

static void fix(st *n)
{
    int i, k;
    n->p.reqs = n->r;
    n->l.accounts = n->a;
    for (i = 0; i < NR; i++) n->r[i].pool = &n->p;
    for (i = 0; i < NS; i++) {
        n->s[i].pool = &n->p;
        n->s[i].calls = n->c[i];
        n->s[i].ledger = &n->l;
        for (k = 0; k < NC; k++) n->c[i][k].s = &n->s[i];
    }
}
static mcp_pcall *moved(st *n, const st *s, const void *c) { return &n->c[0][0] + ((const mcp_pcall *)c - &s->c[0][0]); }
static void copy(st *n, const st *s)
{
    int i, k;
    *n = *s;
    fix(n);
    for (i = 0; i < NR; i++) if (s->r[i].call) n->r[i].call = moved(n, s, s->r[i].call);
    for (i = 0; i < NS; i++) for (k = 0; k < NC; k++) if (s->c[i][k].req) n->c[i][k].req = n->r + (s->c[i][k].req - s->r);
}

static unsigned long long *set;
static size_t cap = 1u << 24, used;
static int visit(const st *s)
{
    unsigned long long h = 1469598103934665603ull;
    int i, k;
#define V(x) do { h ^= (unsigned)(x) + 0x9e3779b9u; h *= 1099511628211ull; h ^= h >> 29; } while (0)
    V(s->p.live); V(s->p.head); V(s->p.stopping);
    for (i = 0; i < NR; i++) { V(s->r[i].state); V(s->r[i].refs); V(s->r[i].outcome); V(s->r[i].effect); V(s->own[i]); V(s->r[i].call ? (mcp_pcall *)s->r[i].call - &s->c[0][0] : -1); }
    for (i = 0; i < NS; i++) {
        const mcp_session *q = &s->s[i];
        V(q->state); V(q->refusing); V(q->charged); V(q->unproven); V(q->gen); V(q->lent); V(q->quarantined); V(q->failures); V(q->head); V(q->tail);
        for (k = 0; k < NC; k++) { V(s->c[i][k].state); V(s->c[i][k].req ? s->c[i][k].req - s->r : -1); V(s->c[i][k].next); }
    }
    V(s->a[0].strikes); V(s->a[1].strikes); V(s->live[0]); V(s->live[1]); V(s->live[2]); V(s->opens); V(s->hangs); V(s->stopped); V(s->calls_left); V(s->past); for (i = 0; i < NS; i++) V(s->fail[i]);
    for (i = 0; i < NH; i++) { V(s->hold_s[i]); V(s->hold_c[i]); V(s->hold_g[i]); }
    if (!h) h = 1;
    for (i = 0;; i++) {
        size_t x = (size_t)((h + (unsigned long long)i) & (cap - 1));
        if (set[x] == h) return 0;
        if (!set[x]) { set[x] = h; if (++used > cap / 2) { printf("table full\n"); exit(2); } return 1; }
    }
}

/* Owner and worker in one go: the interleavings inside are test_prov's matter. */
static int dispatch(st *n, int k)
{
    mcp_req *r = mcp_pool_create(&n->p), *t;
    mcp_pcall *c;
    if (!r) return -1;
    mcp_req_submit(r);
    t = mcp_pool_take(&n->p);
    CHECK(t == r);
    c = mcp_prov_reserve(&n->s[k]);
    if (c && mcp_prov_post(c, r)) { n->own[r - n->r] = k; return (int)(r - n->r); }
    mcp_req_finish(r);
    mcp_req_release(r);
    mcp_req_release(r);
    return -1;
}
/* After an answer: the worker's second half and the owner's end. */
static int reap(st *n)
{
    mcp_req *t;
    int done = 0, i;
    while ((t = mcp_pool_take(&n->p)) != NULL) {
        mcp_prov_consumed(t->call, t);
        mcp_req_finish(t);
        mcp_req_release(t);
        done++;
    }
    for (i = 0; i < NR; i++)
        if (n->own[i] >= 0 && mcp_req_outcome(&n->r[i]) != MCP_O_NONE) { n->own[i] = -1; mcp_req_release(&n->r[i]); }
    return done;
}

static int round_trip(st *n, int k)
{
    int r = dispatch(n, k), ok;
    mcp_pcall *c;
    if (r < 0) return 0;
    c = mcp_prov_take(&n->s[k], n->s[k].gen);
    if (!c) return 0;
    ok = mcp_prov_answer(c, c->serial, 1, 0) == 1 && mcp_req_outcome(&n->r[r]) == MCP_O_NONE;
    { mcp_req *t = mcp_pool_take(&n->p); ok = ok && t == &n->r[r]; if (t) { mcp_prov_consumed(t->call, t); mcp_req_finish(t); mcp_req_release(t); } }
    ok = ok && mcp_req_outcome(&n->r[r]) == MCP_O_DONE;
    mcp_req_release(&n->r[r]);
    n->own[r] = -1;
    return ok;
}

/* Operations of ended strangers' sessions that are still out, counted afresh. */
static int owed_of(const st *s)
{
    int i, k, n = 0;
    for (i = 0; i < KNOWN; i++)
        for (k = 0; k < NC; k++) if (s->s[i].state != MCP_P_OPEN && s->c[i][k].state == MCP_K_DETACHED) n++;
    return n;
}

static void invariants(st *s)
{
    size_t u[2] = { 0, 0 }, q[2] = { 0, 0 };
    int i, k;
    for (i = 0; i < NS; i++) {
        int acc = s->s[i].account, lent = 0, any = 0;
        if (s->s[i].charged) u[acc] += BLOCK;
        for (k = 0; k < NC; k++) {
            int cs = s->c[i][k].state, h, held = 0;
            if (cs == MCP_K_DETACHED) q[acc] += CAP;
            if (cs == MCP_K_DETACHED || cs == MCP_K_TAKEN) lent++;
            if (cs != MCP_K_FREE) any = 1;
            for (h = 0; h < NH; h++) if (s->hold_s[h] == i && s->hold_c[h] == k) { held++; CHECK(s->hold_g[h] == s->s[i].gen); }
            CHECK(held == (cs == MCP_K_DETACHED || cs == MCP_K_TAKEN));     /* never two holders, never a stale one */
        }
        CHECK(lent == s->s[i].lent);
        if (any || s->s[i].state == MCP_P_OPEN) CHECK(s->s[i].charged);
        if (lent) CHECK(mcp_prov_pinned(&s->s[i]));
        if (i < KNOWN && s->live[i]) CHECK(s->s[i].gen != s->live[i] || mcp_prov_pinned(&s->s[i]));
    }
    CHECK(s->a[0].strikes >= 0 && s->a[0].strikes <= MCP_STRIKES_MAX);
    for (i = 0; i < 2; i++) { CHECK(s->a[i].used == u[i] && s->a[i].quarantined == q[i]); CHECK(u[i] <= s->a[i].max); }
    CHECK(s->a[0].strikes == s->past);
    CHECK(s->a[0].owed == owed_of(s));
    for (i = 0; i < KNOWN; i++) if (s->s[i].state == MCP_P_OPEN) {
        CHECK(s->s[i].failures == s->fail[i]);
        CHECK(s->s[i].failures >= 0);
        /* one success never pays for what is still out; being out of calls is never for ever */
        if (s->s[i].quarantined == 0) CHECK(!s->s[i].refusing);
        if (s->s[i].refusing) CHECK(s->s[i].quarantined > 0);
    }
    CHECK(s->l.used == u[0] + u[1] && s->l.used <= s->l.total && s->l.quarantined == q[0] + q[1]);
    /* strangers, however often they came, never eat the reserve */
    CHECK(s->l.total - s->l.used >= s->a[1].reserved - (u[1] < s->a[1].reserved ? u[1] : s->a[1].reserved));

    if (!s->stopped) {
        st n;
        copy(&n, s);
        /* a stranger that did nothing wrong is served, whatever the others did */
        for (k = 0; k < strangers; k++) {
            st h;
            int f, freec = 0, freer = 0;
            copy(&h, s);
            for (f = 0; f < NC; f++) if (h.c[k][f].state == MCP_K_FREE) freec = 1;
            for (f = 0; f < NR; f++) if (h.r[f].state == MCP_R_FREE) freer = 1;
            if (h.s[k].state == MCP_P_OPEN && h.s[k].quarantined == 0 && h.s[k].head < 0 && freec && freer) CHECK(!h.s[k].refusing && round_trip(&h, k));
        }
        if (n.s[KNOWN].state == MCP_P_OPEN) {
            int room = 0;
            for (i = 0; i < NR; i++) if (n.r[i].state == MCP_R_FREE) room = 1;
            if (room) CHECK(round_trip(&n, KNOWN));             /* the healthy one is served */
            CHECK(mcp_prov_close(&n.s[KNOWN], n.s[KNOWN].gen) == 1);
        }
        CHECK(mcp_prov_open(&n.s[KNOWN], &n.p) == NULL);        /* and may leave and come back */
    }
}

static void explore(const st *in);
#define STEP(ch, k, ...) do { st n; copy(&n, &s); trace[tlen++] = ch; trace[tlen++] = (char)('0' + (k)); __VA_ARGS__; reap(&n); explore(&n); tlen -= 2; } while (0)

static void explore(const st *in)
{
    st s;
    int i, k;
    copy(&s, in);
    invariants(&s);
    if (tlen > 240) { printf("depth\n"); exit(2); }
    if (!visit(&s)) return;
    states++;

    for (k = 0; k < strangers; k++) {
        if (s.opens && !s.stopped) STEP('O', k, {
            size_t before = n.a[0].used; const char *e = mcp_prov_open(&n.s[k], &n.p);
            size_t kept = s.a[1].reserved > s.a[1].used ? s.a[1].reserved - s.a[1].used : 0;
            int may = !s.s[k].charged && s.a[0].quarantined < s.a[0].max_quarantined && s.l.quarantined < s.l.max_quarantined &&
                      before + BLOCK <= s.a[0].max && s.l.used + kept + BLOCK <= s.l.total;
            CHECK((e == NULL) == may); n.opens--;
            if (!e) { n.fail[k] = n.s[k].failures; CHECK(s.s[k].charged == 0 && before + BLOCK <= n.a[0].max && s.a[0].quarantined < s.a[0].max_quarantined);
                      CHECK(n.s[k].failures == (s.a[0].strikes < n.s[k].max_failures ? s.a[0].strikes : n.s[k].max_failures - 1)); }  /* the past is not forgotten */
            else CHECK(n.a[0].used == before); });
        if (s.s[k].state == MCP_P_OPEN && !s.stopped && s.calls_left) STEP('D', k, {
            n.calls_left--; int r = dispatch(&n, k); if (s.s[k].refusing) CHECK(r < 0); });
        if (s.s[k].state == MCP_P_UNUSED) { st n; copy(&n, &s); CHECK(mcp_prov_take(&n.s[k], 0) == NULL && mcp_prov_close(&n.s[k], 0) == 1); mcp_prov_gone(&n.s[k], 0); CHECK(n.s[k].state == MCP_P_UNUSED); }
        else if (s.s[k].head >= 0) STEP('T', k, {
            mcp_pcall *c = mcp_prov_take(&n.s[k], n.s[k].gen); int h = 0; while (n.hold_s[h] >= 0) h++; CHECK(h < NH);
            n.hold_s[h] = k; n.hold_c[h] = (int)(c - n.c[k]); n.hold_g[h] = n.s[k].gen; n.hold_n[h] = c->serial; CHECK(c->serial != n.last[k][n.hold_c[h]]); n.last[k][n.hold_c[h]] = c->serial; });
        if (s.s[k].state == MCP_P_OPEN) {
            STEP('G', k, { n.past = n.past + n.s[k].failures > MCP_STRIKES_MAX ? MCP_STRIKES_MAX : n.past + n.s[k].failures; n.live[k] = n.s[k].gen; mcp_prov_gone(&n.s[k], 0); });
            STEP('E', k, { int h; n.past = n.past + n.s[k].failures > MCP_STRIKES_MAX ? MCP_STRIKES_MAX : n.past + n.s[k].failures; mcp_prov_gone(&n.s[k], 1); for (h = 0; h < NH; h++) if (n.hold_s[h] == k && n.hold_g[h] == s.s[k].gen) n.hold_s[h] = n.hold_c[h] = -1;
                           CHECK(n.s[k].lent == 0); if (!n.s[k].charged) CHECK(!mcp_prov_pinned(&n.s[k])); });
            STEP('K', k, { n.past = n.past + n.s[k].failures > MCP_STRIKES_MAX ? MCP_STRIKES_MAX : n.past + n.s[k].failures; mcp_prov_close(&n.s[k], n.s[k].gen); });
        }
        /* a former provider that never noticed: it must not reach the new session */
        if (s.live[k] && s.s[k].gen != s.live[k]) {
            st n;
            mcp_pcall *c;
            copy(&n, &s);
            c = mcp_prov_take(&n.s[k], n.live[k]);
            CHECK(c == NULL);
            CHECK(mcp_prov_over(&n.s[k], n.live[k]));
            n.s[k].dirty = 0;
            mcp_prov_signal(&n.s[k], n.live[k]);
            CHECK(n.s[k].dirty == 0);
            CHECK(mcp_prov_close(&n.s[k], n.live[k]) == 1);
            CHECK(n.s[k].state == s.s[k].state && n.s[k].gen == s.s[k].gen);
        }
        if (s.live[k]) STEP('L', k, { if (mcp_prov_close(&n.s[k], n.live[k])) n.live[k] = 0; });
    }
    /* An answer that is not the one due - repeated, late, of an earlier session, or of a
     * provider wrongly taken for ended - changes nothing at all. */
    for (i = 0; i < NS; i++) for (k = 0; k < NC; k++) {
        uint64_t nser;
        for (nser = 0; nser <= s.c[i][k].serial + 1; nser++) {
            st n, m;
            int h, due = 0;
            for (h = 0; h < NH; h++) if (s.hold_s[h] == i && s.hold_c[h] == k && s.hold_n[h] == nser) due = 1;
            if (due) continue;
            copy(&n, &s);
            copy(&m, &s);
            if (s.s[i].state != MCP_P_UNUSED) CHECK(mcp_prov_answer(&n.c[i][k], nser, 1, 1) == 0);
            fix(&n); fix(&m);
            CHECK(n.c[i][k].state == m.c[i][k].state && (n.c[i][k].req ? n.c[i][k].req - n.r : -1) == (m.c[i][k].req ? m.c[i][k].req - m.r : -1) && n.s[i].lent == m.s[i].lent && n.s[i].failures == m.s[i].failures &&
                  n.s[i].quarantined == m.s[i].quarantined && n.l.used == m.l.used && n.l.quarantined == m.l.quarantined && n.p.head == m.p.head && n.a[0].strikes == m.a[0].strikes);
        }
    }
    for (i = 0; i < NH; i++) if (s.hold_s[i] >= 0) STEP('A', i, {
        mcp_pcall *c = &n.c[n.hold_s[i]][n.hold_c[i]]; int was = c->state, d; d = mcp_prov_answer(c, n.hold_n[i], 1, 0);
        CHECK(d == (was == MCP_K_TAKEN));
        { int b = s.hold_s[i], open = s.s[b].state == MCP_P_OPEN;
          if (b != KNOWN && d) { if (n.past > owed_of(&n)) n.past--; if (open) { int floor_ = n.s[b].quarantined; if (n.fail[b] > floor_) n.fail[b]--; } }
          if (b != KNOWN && !d && was == MCP_K_DETACHED) { if (open) { if (n.s[b].quarantined == 0 && n.fail[b] >= n.s[b].max_failures) n.fail[b] = n.s[b].max_failures - 1; } } }
        n.hold_s[i] = n.hold_c[i] = -1; });
    for (i = 0; i < NR; i++) if (s.own[i] >= 0 && s.hangs && s.r[i].state == MCP_R_WAITING) STEP('H', i, {
        int k_ = n.own[i], out = n.r[i].call && ((mcp_pcall *)n.r[i].call)->state == MCP_K_TAKEN;
        CHECK(mcp_req_cancel(&n.r[i], MCP_O_TIMEOUT) == 1); n.hangs--; if (out && k_ < KNOWN) n.fail[k_]++; });
    if (!s.stopped) STEP('S', 0, {
        int x; mcp_pool_stop(&n.p); n.stopped = 1;
        for (x = 0; x < strangers; x++) if (n.s[x].state == MCP_P_OPEN) { n.past = n.past + n.s[x].failures > MCP_STRIKES_MAX ? MCP_STRIKES_MAX : n.past + n.s[x].failures; n.live[x] = n.s[x].gen; mcp_prov_gone(&n.s[x], 0); }
        mcp_prov_close(&n.s[KNOWN], n.s[KNOWN].gen); });
    else {
        /* Ended with memory lent: every late answer and leave brings it back, all of it. */
        st n;
        int x;
        copy(&n, &s);
        for (x = 0; x < NS; x++) { int lent = n.s[x].lent; if (lent) CHECK(mcp_prov_pinned(&n.s[x])); }
        for (x = 0; x < NH; x++) if (n.hold_s[x] >= 0) CHECK(mcp_prov_answer(&n.c[n.hold_s[x]][n.hold_c[x]], n.hold_n[x], 1, 0) == 0);
        for (x = 0; x < KNOWN; x++) if (n.live[x]) CHECK(mcp_prov_close(&n.s[x], n.live[x]) == 1);
        reap(&n);
        CHECK(n.l.used == 0 && n.l.quarantined == 0 && mcp_pool_idle(&n.p));
        for (x = 0; x < NS; x++) CHECK(!mcp_prov_pinned(&n.s[x]));
    }
}

int main(void)
{
    static const mcp_pool_ops ops = { nop, nop, nop, nop, NULL };
    /* total, strangers' max, strangers' quarantine, endpoint quarantine, per session quarantine, timeouts, known one away, strangers */
    static const int conf[][8] = { { 300, 100, 1000, 1000, 2, 2, 0, 2 }, { 300, 200, 1000, 10, 2, 2, 0, 2 }, { 200, 200, 1000, 1000, 2, 2, 1, 2 }, { 300, 200, 20, 1000, 2, 2, 0, 2 }, { 300, 200, 10, 10, 1, 1, 0, 2 }, { 250, 200, 1000, 1000, 1, 2, 0, 2 }, { 400, 300, 1000, 1000, 1, 2, 0, 3 }, { 400, 300, 20, 1000, 2, 2, 0, 3 }, { 300, 300, 1000, 1000, 1, 1, 1, 3 } };
    st s;
    size_t g;
    int i, k;
    set = calloc(cap, sizeof *set);
    for (g = 0; g < sizeof conf / sizeof *conf; g++) {
        memset(&s, 0, sizeof s);
        fix(&s);
        mcp_pool_init(&s.p, &ops, s.r, NR);
        s.l.total = (size_t)conf[g][0]; s.l.max_quarantined = (size_t)conf[g][3]; s.l.count = 2;
        s.a[0].max = (size_t)conf[g][1]; s.a[0].max_quarantined = (size_t)conf[g][2];
        s.a[1].max = BLOCK; s.a[1].reserved = BLOCK; s.a[1].max_quarantined = 1000;
        for (i = 0; i < NS; i++) {
            s.s[i].ncalls = NC; s.s[i].max_quarantine = conf[g][4]; s.s[i].max_failures = conf[g][5]; s.s[i].wake = nop;
            s.s[i].account = i == KNOWN; s.s[i].block = BLOCK;
            for (k = 0; k < NC; k++) s.c[i][k].cap = CAP;
        }
        for (i = 0; i < NR; i++) s.own[i] = -1;
        for (i = 0; i < NH; i++) s.hold_s[i] = s.hold_c[i] = -1;
        strangers = conf[g][7];
        s.opens = 3; s.hangs = 1; s.calls_left = strangers == 3 ? 2 : 3;
        if (!conf[g][6]) CHECK(mcp_prov_open(&s.s[KNOWN], &s.p) == NULL);    /* 1: away, its reserve must wait for it */
        memset(set, 0, cap * sizeof *set);
        used = 0;
        explore(&s);
    }
    /* Permanent loss stays counted until the endpoint says otherwise, explicitly. */
    {
        mcp_pcall *c;
        strangers = 1;
        memset(&s, 0, sizeof s);
        fix(&s);
        mcp_pool_init(&s.p, &ops, s.r, NR);
        s.l.total = 300; s.l.max_quarantined = 1000; s.l.count = 2;
        s.a[0].max = 200; s.a[0].max_quarantined = 10;
        for (i = 0; i < NS; i++) { s.s[i].ncalls = NC; s.s[i].max_quarantine = 1; s.s[i].max_failures = 1; s.s[i].wake = nop; s.s[i].block = BLOCK; for (k = 0; k < NC; k++) s.c[i][k].cap = CAP; }
        for (i = 0; i < NR; i++) s.own[i] = -1;
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL && dispatch(&s, 0) >= 0);
        c = mcp_prov_take(&s.s[0], s.s[0].gen);
        mcp_prov_gone(&s.s[0], 0);
        reap(&s);
        for (i = 0; i < 50; i++) CHECK(mcp_prov_open(&s.s[1], &s.p) != NULL);   /* trying again changes nothing */
        mcp_prov_limits(&s.s[0], 0, 200, 0, 20);
        CHECK(mcp_prov_open(&s.s[1], &s.p) == NULL);
        CHECK(s.a[0].used == 2 * BLOCK && s.a[0].quarantined == CAP);           /* the loss is still there */
        CHECK(mcp_prov_open(&s.s[2], &s.p) != NULL);
        CHECK(mcp_prov_answer(c, c->serial, 1, 0) == 0 && s.a[0].quarantined == 0 && s.a[0].used == BLOCK);
        CHECK(mcp_prov_open(&s.s[2], &s.p) == NULL);                            /* and what returns, returns */
    }
    /* Identity of an operation over its whole life, at the far end of the range too: only
     * the taking that is out can be answered, once. */
    {
        mcp_pcall *c;
        uint64_t old;
        int x;
        memset(&s, 0, sizeof s);
        fix(&s);
        mcp_pool_init(&s.p, &ops, s.r, NR);
        s.l.total = 300; s.l.max_quarantined = 1000; s.l.count = 2; s.a[0].max = 200; s.a[0].max_quarantined = 1000;
        s.s[0].ncalls = 1; s.s[0].max_quarantine = 2; s.s[0].max_failures = 9; s.s[0].wake = nop; s.s[0].block = BLOCK;
        s.c[0][0].cap = CAP;
        for (i = 0; i < NR; i++) s.own[i] = -1;
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL);
        s.c[0][0].serial = ((uint64_t)1 << 32) - 2;             /* 32 bits would come round here */
        for (x = 0; x < 6; x++) {
            int q = dispatch(&s, 0);
            c = mcp_prov_take(&s.s[0], s.s[0].gen);
            old = c->serial;
            CHECK(mcp_prov_answer(c, old - 1, 1, 0) == 0 && mcp_prov_answer(c, old + 1, 1, 0) == 0 && mcp_prov_answer(c, old - ((uint64_t)1 << 32), 1, 0) == 0);
            CHECK(s.r[q].state == MCP_R_WAITING);
            CHECK(mcp_prov_answer(c, old, 1, 0) == 1);
            CHECK(mcp_prov_answer(c, old, 1, 0) == 0);          /* again, before it was consumed */
            reap(&s);
            CHECK(mcp_prov_answer(c, old, 1, 0) == 0);          /* and after */
            q = dispatch(&s, 0);
            CHECK(mcp_prov_answer(c, old, 1, 0) == 0);          /* posted again, not taken */
            CHECK(mcp_prov_take(&s.s[0], s.s[0].gen) == c && c->serial != old);
            CHECK(mcp_prov_answer(c, old, 1, 0) == 0 && s.r[q].state == MCP_R_WAITING);
            CHECK(mcp_prov_answer(c, c->serial, 1, 0) == 1);
            reap(&s);
        }
        /* a provider declared ended that was not: its answer is nobody's */
        dispatch(&s, 0);
        c = mcp_prov_take(&s.s[0], s.s[0].gen);
        old = c->serial;
        mcp_prov_gone(&s.s[0], 1);
        reap(&s);
        CHECK(mcp_prov_answer(c, old, 1, 0) == 0);
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL);
        CHECK(dispatch(&s, 0) >= 0 && mcp_prov_take(&s.s[0], s.s[0].gen) == c);
        CHECK(mcp_prov_answer(c, old, 1, 0) == 0 && s.s[0].lent == 1);
        CHECK(mcp_prov_close(&s.s[0], s.s[0].gen - 1) == 1 && s.s[0].state == MCP_P_OPEN);
    }
    /* What a shared account does NOT promise: a well-behaved stranger may find no room. */
    {
        memset(&s, 0, sizeof s);
        fix(&s);
        mcp_pool_init(&s.p, &ops, s.r, NR);
        s.l.total = 1000; s.l.max_quarantined = 1000; s.l.count = 2; s.a[0].max = 200; s.a[0].max_quarantined = 1000;
        for (i = 0; i < NS; i++) { s.s[i].ncalls = NC; s.s[i].max_quarantine = 1; s.s[i].max_failures = 1; s.s[i].wake = nop; s.s[i].block = BLOCK; for (k = 0; k < NC; k++) s.c[i][k].cap = CAP; }
        for (i = 0; i < NR; i++) s.own[i] = -1;
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL && mcp_prov_open(&s.s[1], &s.p) == NULL);
        for (i = 0; i < 100; i++) CHECK(mcp_prov_open(&s.s[2], &s.p) != NULL);      /* for as long as they stay */
        CHECK(round_trip(&s, 0) && round_trip(&s, 1));          /* those in are served */
        s.s[2].account = 1; s.a[1].max = 100; s.a[1].max_quarantined = 1000;
        CHECK(mcp_prov_open(&s.s[2], &s.p) == NULL);            /* unless the endpoint gives it another account */
    }
    /* From the worst past, good conduct brings an account back, and never instantly. */
    {
        int good = 0;
        memset(&s, 0, sizeof s);
        fix(&s);
        mcp_pool_init(&s.p, &ops, s.r, NR);
        s.l.total = 300; s.l.max_quarantined = 1000; s.l.count = 2;
        s.a[0].max = 200; s.a[0].max_quarantined = 1000; s.a[0].strikes = MCP_STRIKES_MAX;
        s.s[0].ncalls = NC; s.s[0].max_quarantine = 1; s.s[0].max_failures = 3; s.s[0].wake = nop; s.s[0].block = BLOCK;
        for (i = 0; i < NR; i++) s.own[i] = -1;
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL && s.s[0].failures == 2 && !s.s[0].refusing);
        while (s.a[0].strikes && good < 100) { CHECK(round_trip(&s, 0)); good++; }
        /* the past has an end: it cannot grow beyond what good conduct can mend */
        {
            st x;
            copy(&x, &s);
            x.a[0].strikes = MCP_STRIKES_MAX;
            x.s[0].failures = 2;
            mcp_prov_gone(&x.s[0], 1);
            CHECK(x.a[0].strikes == MCP_STRIKES_MAX);
        }
        CHECK(good == MCP_STRIKES_MAX && s.s[0].failures == 0);
        mcp_prov_close(&s.s[0], s.s[0].gen);
        CHECK(mcp_prov_open(&s.s[0], &s.p) == NULL && s.s[0].failures == 0);
    }
    printf("ledger model: %ld states, %ld checks, %ld failures\n", states, checks, fails);
    return fails != 0;
}
