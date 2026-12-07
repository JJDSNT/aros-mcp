/* Every system call of a server's start that can fail is made to fail in turn (the
 * workers' own included). It must say so, leave nothing and start again. Bench only. */
#include "../../src/net/plat.h"
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
static volatile int countdown = -1, hit;
static const char *volatile what;
static int fail(const char *w)
{
    int f = 0;
    Forbid();
    if (countdown >= 0 && countdown-- == 0) { f = hit = 1; what = w; }
    Permit();
    return f;
}
static BYTE r1(LONG n) { return AllocSignal(n); }
static struct Library *r2(CONST_STRPTR n, ULONG v) { return OpenLibrary(n, v); }
static struct MsgPort *r3(void) { return CreateMsgPort(); }
static APTR r4(struct MsgPort *p, ULONG n) { return CreateIORequest(p, n); }
static BYTE r5(CONST_STRPTR n, ULONG u, struct IORequest *r, ULONG f) { return OpenDevice(n, u, r, f); }
static struct Process *r6(struct TagItem *t) { return CreateNewProc(t); }
#undef AllocSignal
#undef OpenLibrary
#undef CreateMsgPort
#undef CreateIORequest
#undef OpenDevice
#undef CreateNewProc
#define AllocSignal(n) (fail("AllocSignal") ? -1 : r1(n))
#define OpenLibrary(n, v) (fail("OpenLibrary") ? NULL : r2((CONST_STRPTR)(n), v))
#define CreateMsgPort() (fail("CreateMsgPort") ? NULL : r3())
#define CreateIORequest(p, n) (fail("CreateIORequest") ? NULL : r4(p, n))
#define OpenDevice(n, u, r, f) (fail("OpenDevice") ? -1 : r5(n, u, r, f))
#define CreateNewProc(t) (fail("CreateNewProc") ? NULL : r6(t))
#include "../../src/net/plat_aros.c"
#include "../../src/net/mcp_loop.h"

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "x");
    return 0;
}
static mcp_node sn[8];
static mcp_tool tool = { "hello", NULL, "x", "{\"type\":\"object\"}", sn, 8, 1, 1, hello, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server srv = { "s", "0", NULL, table, 1, 0, NULL, 0, NULL, 0 };
static plat net;
static int up;
static long tick(void *v) { (void)v; plat_stop(&net); return 0; }
static void ready(void *v) { (void)v; up = 1; plat_set_tick(&net, 0, tick, NULL); }

static int once(void)
{
    static const char *hosts[] = { "127.0.0.1:8771", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8771, { "/mcp", NULL, hosts, 0, NULL }, 1000, 1000, 1000, 0, 0, NULL, 0, 0, 0 };
    mcp_loop *l;
    void *m;
    int rc;
    up = 0;
    if (!plat_init(&net)) return 1;
    m = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    if (!m || mcp_loop_init(m, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &l)) return -1;
    rc = mcp_loop_run(l, &net, ready, NULL);
    plat_done(&net);
    FreeVec(m);
    return rc == 0 ? 0 : rc == -1 && !up ? 1 : -1;
}

int main(void)
{
    int k, rc, bad = 0, r;
    ULONG sigs;
    long mem[3];
    if (mcp_server_add_tool(&srv, &tool)) return 20;
    once();
    sigs = FindTask(NULL)->tc_SigAlloc;
    for (r = 0; r < 3; r++) {
        for (k = 0; ; k++) {
            hit = 0; what = "";
            countdown = k;
            rc = once();
            countdown = -1;
            if (!hit) break;
            if (r == 0 || rc != 1) printf("%d %s: %s\n", k, what, rc == 1 ? "refused" : rc == 0 ? "RAN WITHOUT IT" : "WRONG");
            bad += rc != 1;
            if (FindTask(NULL)->tc_SigAlloc != sigs) { printf("%d %s: signals left\n", k, what); bad++; sigs = FindTask(NULL)->tc_SigAlloc; }
            if (once()) { printf("%d: does not start again\n", k); bad++; }
        }
        Delay(50);
        mem[r] = (long)AvailMem(MEMF_ANY);
    }
    printf("start: %d points, %d failures, memory %ld then %ld\n", k, bad, mem[1] - mem[0], mem[2] - mem[1]);
    return bad != 0;
}
