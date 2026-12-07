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
#include <resources/task.h>
#include <utility/hooks.h>
#include <aros/asmcall.h>
#include <proto/task.h>
#include <devices/timer.h>
#include <proto/timer.h>
#include <stdio.h>
#include <stdlib.h>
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
static mcp_account accounts[1] = { { 4096, 0, 4096, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 4096, 4096, 0, 0, accounts, 1 };
static mcp_loop *loop;
static void *mem;
static plat net;
static struct Task *volatile ptask;
static volatile ULONG pid, pmask, pstop, pdone;
static int reopened;
static struct timeval t_quit;
extern struct Device *TimerBase;
static int cycle_ms;
static uint32_t cycle_end;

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
    uint64_t gen = sess.gen;
    pmask = 1UL << sig;
    pid = GetETaskID(FindTask(NULL));
    Forbid();
    ptask = FindTask(NULL);
    Permit();
    while (!quit && !pstop) {
        while (!quit && (c = mcp_prov_take(&sess, gen)) != NULL) {
            if (!strcmp(c->tool->name, "p_hang")) { held = c; continue; }
            if (!strcmp(c->tool->name, "p_quit")) { quit = 1; break; }
            mcp_prov_answer(c, c->serial, c->len, 0);
        }
        if (!quit) Wait(pmask);
    }
    (void)held;
    if (!quit) { if (held) mcp_prov_answer(held, held->serial, 2, 1); while (!mcp_prov_close(&sess, gen)) Delay(1); }
    if (quit) GetSysTime(&t_quit);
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

/* ---- the end-of-task hook ---- */
APTR TaskResBase;
struct Device *TimerBase;
static struct timerequest tr;
static struct Hook hook;
static volatile int told, hook_calls;
static int use_hook;

/* In the context of whoever removes the task, before it goes: mark and signal, no more. */
AROS_UFH3(static IPTR, removed, AROS_UFHA(struct Hook *, h, A0), AROS_UFHA(struct Task *, caller, A2), AROS_UFHA(struct TaskNotifyMsg *, m, A1))
{
    AROS_USERFUNC_INIT
    (void)h; (void)caller;
    if (m && m->tnm_Action == TNA_REMOVED && m->tnm_Task) {
        hook_calls++;
        if (pid && GetETaskID(m->tnm_Task) == pid) { told = 1; net.ops.wake_owner(net.ops.ctx); }
    }
    return 0;
    AROS_USERFUNC_EXIT
}

static long tick(void *v)
{
    (void)v;
    if (cycle_ms && (int32_t)(plat_ms(&net) - cycle_end) >= 0) plat_stop(&net);
    if (pid && (!use_hook || told) && FindTaskByPID(pid) == NULL) {
        struct timeval t;
        GetSysTime(&t);
        printf("%s: found after %ld us, hook ran %d times\n", use_hook ? "hook" : "search",
               (long)(t.tv_secs - t_quit.tv_secs) * 1000000 + (long)t.tv_micro - (long)t_quit.tv_micro, hook_calls);
        told = 0;
        pid = 0;
        mcp_prov_gone(&sess, 1);        /* it passed nothing on: what it had comes back */
        printf("provider ended: idle %d, lent %d\n", mcp_prov_idle(&sess), sess.lent);
        if (!reopened) {
            const char *e = mcp_host_open(&host, &sess, NULL);
            reopened = 1;
            printf("reopen: %s\n", e ? e : "ok");
            if (!e) start();
        }
    }
    if (cycle_ms) return 50;
    return use_hook ? (told ? 1 : -1) : 100;       /* told: it is about to go, look again */
}

static void ready(void *v)
{
    const char *e = mcp_host_open(&host, &sess, NULL);
    (void)v;
    printf("open: %s\n", e ? e : "ok");
    if (!e) start();
    cycle_end = plat_ms(&net) + (uint32_t)cycle_ms;
    plat_set_tick(&net, 0, tick, NULL);
}

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "hello");
    return 0;
}
static mcp_tool plain = { "hello", NULL, "Says hello", "{\"type\":\"object\"}", on, 16, 1, 1, hello, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server srv = { "provtest", "0", NULL, table, 1, 0, NULL, 0, NULL, 0 };

static int round_(void)
{
    static const char *hosts[] = { "127.0.0.1:8767", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8767, { "/mcp", NULL, hosts, 0, NULL }, 5000, 1500, 5000, 0, 0, NULL, 0, 0, 0 };
    long before, after;
    int i, rc;
    Delay(10);
    before = (long)AvailMem(MEMF_ANY);
    mem = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    if (!mem || !plat_init(&net)) return 20;
    if (mcp_loop_init(mem, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &loop)) return 20;
    memset(&sess, 0, sizeof sess);
    for (i = 0; i < 3; i++) { calls[i].buf = buf[i]; calls[i].cap = sizeof buf[i]; }
    sess.name = "process"; sess.ledger = &ledger; sess.block = 3500; sess.calls = calls; sess.ncalls = 3; sess.max_quarantine = 1; sess.max_failures = 5;
    sess.tools = tools; sess.ntools = 3; sess.wake = wake;
    pstop = reopened = told = 0;
    pid = 0;
    mcp_host_init(&host, &srv, sessions, 1, &loop->pool);
    if (use_hook) {
        hook.h_Entry = (HOOKFUNC)removed;
        if (!AddTaskNotifyHook(&hook)) { printf("no hook\n"); use_hook = 0; }
    }
    rc = mcp_loop_run(loop, &net, ready, NULL);
    pstop = 1;
    wake(NULL);
    for (i = 0; i < 100 && ptask; i++) Delay(2);
    Delay(5);
    printf("stopped rc %d done %lu timeout %lu gone %lu; session idle %d lent %d pinned %d\n", rc, loop->n_done, loop->n_timeout, loop->n_gone,
           mcp_prov_idle(&sess), sess.lent, mcp_prov_pinned(&sess));
    if (use_hook) RemTaskNotifyHook(&hook);     /* waits for one that runs */
    printf("host done: %d\n", mcp_host_done(&host));
    plat_done(&net);
    FreeVec(mem);
    Delay(20);
    after = (long)AvailMem(MEMF_ANY);
    printf("memory balance %ld\n", after - before);
    return rc != 0;
}

/* provtest [HOOK] [CYCLES n] */
int main(int argc, char **argv)
{
    int n = 1, rc = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    TaskResBase = OpenResource((CONST_STRPTR)"task.resource");
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    while (--argc > 0) {
        if (!strcmp(argv[argc], "HOOK")) use_hook = TaskResBase != NULL;
        else if (atoi(argv[argc])) { n = atoi(argv[argc]); cycle_ms = 600; }
    }
    if (mcp_server_add_tool(&srv, &plain)) return 20;
    while (n-- > 0) rc |= round_();
    CloseDevice((struct IORequest *)&tr);
    return rc;
}
