/* Model C on AROS: an endpoint and a provider in another process. The provider
 * answers p_echo, keeps p_hang, and for p_quit ends its process holding the call.
 * The endpoint finds an ended provider by its task id. Bench only. */
#include "../../src/net/mcp_loop.h"
#include "../../src/core/mcp_host.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static mcp_node sn[3][16], on[16];
static mcp_tool tools[3] = {
    { "p_echo", NULL, "Echo", "{\"type\":\"object\"}", sn[0], 16, 1, 1, NULL, NULL, { 0, 0, 0 } },
    { "p_hang", NULL, "Keeps the call", "{\"type\":\"object\"}", sn[1], 16, 1, 1, NULL, NULL, { 0, 0, 0 } },
    { "p_quit", NULL, "Ends the provider", "{\"type\":\"object\"}", sn[2], 16, 1, 1, NULL, NULL, { 0, 0, 0 } },
};
static mcp_session sess;
static mcp_session *sessions[1] = { &sess };
static mcp_pcall calls[3];
static char buf[3][1024];
static mcp_host host;
static mcp_loop *loop;
static struct Task *volatile ptask;
static volatile ULONG pid, pmask, pstop, pdone;
static int reopened;

/* Forbid: the task may only be signalled while it exists. */
static void wake(void *v)
{
    (void)v;
    Forbid();
    if (ptask) Signal(ptask, pmask);
    Permit();
}

static void provider(void)
{
    BYTE sig = AllocSignal(-1);
    mcp_pcall *c, *held = NULL;
    int quit = 0;
    pmask = 1UL << sig;
    pid = GetETaskID(FindTask(NULL));
    Forbid();
    ptask = FindTask(NULL);
    Permit();
    while (!quit && !pstop) {
        while (!quit && (c = mcp_prov_take(&sess)) != NULL) {
            if (!strcmp(c->tool->name, "p_hang")) { held = c; continue; }
            if (!strcmp(c->tool->name, "p_quit")) { quit = 1; break; }
            mcp_prov_answer(c, c->len, 0);
        }
        if (!quit) Wait(pmask);
    }
    (void)held;
    if (!quit) { if (held) mcp_prov_answer(held, 2, 1); while (!mcp_prov_close(&sess)) Delay(1); }
    Forbid();
    ptask = NULL;
    FreeSignal(sig);
    pdone++;
}

static int start(void)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)provider }, { NP_Name, (IPTR)"mcp provider" }, { NP_StackSize, 16384 }, { TAG_DONE, 0 } };
    pid = 0;
    return CreateNewProc(t) != NULL;
}

static long tick(void *v)
{
    (void)v;
    if (pid && FindTaskByPID(pid) == NULL) {
        pid = 0;
        mcp_prov_gone(&sess, 1);        /* it passed nothing on: what it had comes back */
        printf("provider ended: idle %d, lent %d\n", mcp_prov_idle(&sess), sess.lent);
        if (!reopened) {
            const char *e = mcp_host_open(&host, &sess);
            reopened = 1;
            printf("reopen: %s\n", e ? e : "ok");
            if (!e) start();
        }
    }
    return 100;
}

static void ready(void *v)
{
    const char *e = mcp_host_open(&host, &sess);
    (void)v;
    printf("open: %s\n", e ? e : "ok");
    if (!e) start();
    plat_set_tick(0, tick, NULL);
}

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "hello");
    return 0;
}
static mcp_tool plain = { "hello", NULL, "Says hello", "{\"type\":\"object\"}", on, 16, 1, 1, hello, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server srv = { "provtest", "0", NULL, table, 1, 0, NULL, 0, NULL };

int main(void)
{
    static const char *hosts[] = { "127.0.0.1:8767", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8767, { "/mcp", NULL, hosts, MCP_LOOP_BODY }, 2, 5000, 1500, 5000, 0, 0 };
    long before, after;
    int i, rc;
    setvbuf(stdout, NULL, _IONBF, 0);
    Delay(10);
    before = (long)AvailMem(MEMF_ANY);
    loop = AllocVec(sizeof *loop, MEMF_ANY | MEMF_CLEAR);
    if (!loop || mcp_server_add_tool(&srv, &plain) || !plat_init()) return 20;
    for (i = 0; i < 3; i++) { calls[i].buf = buf[i]; calls[i].cap = sizeof buf[i]; }
    sess.name = "process"; sess.calls = calls; sess.ncalls = 3; sess.max_quarantine = 1; sess.max_timeouts = 5;
    sess.tools = tools; sess.ntools = 3; sess.wake = wake;
    mcp_host_init(&host, &srv, sessions, 1, &loop->pool);
    rc = mcp_loop_run(loop, &cfg, &srv, ready, NULL);
    pstop = 1;
    wake(NULL);
    for (i = 0; i < 100 && ptask; i++) Delay(2);
    Delay(5);
    printf("stopped rc %d done %lu timeout %lu gone %lu; session idle %d lent %d\n", rc, loop->n_done, loop->n_timeout, loop->n_gone,
           mcp_prov_idle(&sess), sess.lent);
    plat_done();
    FreeVec(loop);
    Delay(20);
    after = (long)AvailMem(MEMF_ANY);
    printf("memory balance %ld\n", after - before);
    return rc != 0;
}
