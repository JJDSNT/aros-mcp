/* Turns for plain tools, exhaustively: three requests, two workers, one turn, any
 * request cancelled at any point, shutdown at any point. */
#include "../../src/core/mcp_pool.h"
#include <stdio.h>
#include <unistd.h>
#include <string.h>
static long checks, fails, ends;
static char trace[96];
#define CHECK(x) do { checks++; if (!(x)) { fails++; if (fails < 12) printf("FAIL %d %s [%s]\n", __LINE__, #x, trace); if (fails >= 12) (fflush(stdout), _exit(1)); } } while (0)
static void nop(void *c) { (void)c; }
enum { NR = 3, NW = 2 };
typedef struct { mcp_pool p; mcp_req r[NR]; int own[NR], w[NW], pc[NW], cancels, stopped; } st;
static void copy(st *n, const st *s) { int i; *n = *s; n->p.reqs = n->r; for (i = 0; i < NR; i++) n->r[i].pool = &n->p; }
static void explore(const st *in, int d)
{
    st s;
    int i, any = 0, sync = 0, k;
    copy(&s, in);
    for (i = 0; i < NW; i++) if (s.pc[i] == 2) sync++;
    CHECK(s.p.sync == sync && (s.stopped || sync <= s.p.max_sync));
    for (i = 0; i < NR; i++) {
        int refs = s.own[i];
        for (k = 0; k < NW; k++) if (s.w[k] == i) refs++;
        for (k = s.p.head; k >= 0; k = s.r[k].next) if (k == i) refs++;
        for (k = s.p.parked; k >= 0; k = s.r[k].next) if (k == i) refs++;
        CHECK(s.r[i].refs == refs);
    }
    /* somebody waits for a turn only while a turn is taken: nothing is forgotten */
    if (s.p.parked >= 0) CHECK(sync > 0 && !s.stopped);
#define STEP(ch, ...) do { st n; copy(&n, &s); trace[d] = ch; trace[d + 1] = 0; any = 1; __VA_ARGS__; explore(&n, d + 1); trace[d] = 0; } while (0)
    for (i = 0; i < NW; i++) {
        if (s.pc[i] == 0 && s.p.head >= 0) STEP((char)('1' + i), { mcp_req *r = mcp_pool_take(&n.p); if (r) { CHECK(r->outcome == MCP_O_NONE && !r->cancel); n.w[i] = (int)(r - n.r); n.pc[i] = 1; } });
        if (s.pc[i] == 1) STEP((char)('3' + i), { if (mcp_req_enter(&n.r[n.w[i]])) n.pc[i] = 2; else { n.pc[i] = 0; n.w[i] = -1; } });
        if (s.pc[i] == 2) STEP((char)('5' + i), { mcp_req_leave(&n.p); mcp_req_finish(&n.r[n.w[i]]); mcp_req_release(&n.r[n.w[i]]); n.pc[i] = 0; n.w[i] = -1; });
    }
    for (i = 0; i < NR; i++) if (s.own[i]) {
        if (s.r[i].state == MCP_R_TERMINAL) { if (!any || s.cancels == 0) STEP((char)('a' + i), { mcp_req_release(&n.r[i]); n.own[i] = 0; }); }
        else if (s.cancels) STEP((char)('x' + i), {
            int q = n.r[i].state == MCP_R_QUEUED, z; for (z = n.p.parked; z >= 0; z = n.r[z].next) if (z == i) q = 1; CHECK(mcp_req_cancel(&n.r[i], MCP_O_CANCELLED) == 1); if (q) CHECK(n.r[i].effect == MCP_E_NONE);
            mcp_req_release(&n.r[i]); n.own[i] = 0; n.cancels--; });
    }
    if (!s.stopped) { int was = any; STEP('S', { mcp_pool_stop(&n.p); n.stopped = 1; CHECK(n.p.parked < 0); }); any = was; }
    if (!any) { ends++; CHECK(mcp_pool_idle(&s.p)); CHECK(s.p.parked < 0 && s.p.head < 0); }
}
int main(void)
{
    static const mcp_pool_ops ops = { nop, nop, nop, nop, NULL };
    st s;
    int i;
    memset(&s, 0, sizeof s);
    mcp_pool_init(&s.p, &ops, s.r, NR);
    s.p.max_sync = 1;
    for (i = 0; i < NW; i++) s.w[i] = -1;
    for (i = 0; i < NR; i++) { mcp_req *r = mcp_pool_create(&s.p); s.own[i] = 1; mcp_req_submit(r); }
    s.cancels = 2;
    explore(&s, 0);
    printf("turns: %ld schedules, %ld checks, %ld failures\n", ends, checks, fails);
    return fails != 0;
}
