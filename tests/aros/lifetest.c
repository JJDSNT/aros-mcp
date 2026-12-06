/* L5 of ISSUE-0012: expunge with everything, and tasks that go without cleaning up.
 * Children of this program open the library, make endpoints, sessions and calls, and end
 * without closing anything (a normal end: their process is removed), or are removed while they
 * wait in Wait() (never inside bsdsocket.library: removing a task blocked in WaitSelect() would
 * leave the stack pointing at it, which is not the library's to make safe). Checks that what a
 * gone task abandoned is recovered, that what is not quiescent is not, that the reason for a
 * refused expunge is visible, and that the library unloads at the end and loads again. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct Library *McpLibBase;
static int fails;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)
#define Q(w) McpQuery(McpLibBase, (w))

static struct Library *loaded(void)
{
    struct Library *l;
    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, "mcp.library");
    Permit();
    return l;
}
/* An expunge asked: refused while held, but what can be reclaimed is reclaimed first. */
static void try_expunge(void)
{
    struct Library *l;
    Forbid();
    if ((l = (struct Library *)FindName(&SysBase->LibList, "mcp.library")) != NULL) RemLibrary(l);
    Permit();
}

/* ---- plain tools, in this program's code, which stays loaded ---- */
static int hi(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "hi");
    return 0;
}
static APTR endpoint(int port, int sessions, mcp_tool_fn fn, const char *name)
{
    struct TagItem ct[] = { { MCPA_Small, TRUE }, { MCPA_Port, (IPTR)port }, { MCPA_RunMs, 8000 }, { MCPA_MaxTools, 1 },
                            { MCPA_SchemaNodes, 8 }, { MCPA_Sessions, (IPTR)sessions }, { MCPA_SessionCalls, 2 },
                            { MCPA_CallBytes, 512 }, { TAG_DONE, 0 } };
    struct TagItem tt[] = { { MCPT_Name, (IPTR)name }, { MCPT_Description, (IPTR)"test" }, { MCPT_Exposed, TRUE },
                            { MCPT_Function, (IPTR)fn }, { MCPT_SchemaNodes, 8 }, { TAG_DONE, 0 } };
    APTR e = McpEpCreate(ct);
    if (e && fn && McpEpAddTool(e, tt)) { McpEpDispose(e); return NULL; }
    if (e && McpEpStart(e)) { McpEpDispose(e); return NULL; }
    return e;
}

static APTR call_to(int port, long timeout)
{
    struct TagItem t[] = { { MCPC_Port, (IPTR)port }, { MCPC_TimeoutMs, (IPTR)timeout }, { MCPC_Answer, 4096 },
                           { MCPC_Nodes, 256 }, { MCPC_List, 4096 }, { MCPC_ListNodes, 256 }, { TAG_DONE, 0 } };
    return McpCallCreate(t);
}

/* ---- children ---- */
static struct {
    int what, port;
    APTR ep, call;
    mcp_session *s;
    uint64_t gen;
    volatile int ready, done, held;
    volatile LONG rc;
    volatile ULONG elapsed, status, kind;
    struct Task *volatile task;
} ch;

enum { C_OPEN_AND_END, C_ENDPOINT_AND_END, C_ENDPOINT_AND_LETGO, C_PROVIDER_HOLDS, C_CLIENT, C_CALL_AND_END };
static mcp_node pn[8];
static mcp_tool ptool[1] = { { "held", NULL, "never answered", "{\"type\":\"object\"}", pn, 8, 1, 1, NULL, NULL, { 0, 0, 0 } } };

static void child(void)
{
    struct Library *mine = NULL;
    ch.task = FindTask(NULL);
    switch (ch.what) {
    case C_OPEN_AND_END:
        mine = OpenLibrary("mcp.library", 0);
        break;                                      /* ends without CloseLibrary */
    case C_ENDPOINT_AND_END:
        mine = OpenLibrary("mcp.library", 0);
        ch.ep = endpoint(ch.port, 0, hi, "hi");     /* running; never stopped, disposed, closed */
        break;
    case C_ENDPOINT_AND_LETGO:
        mine = OpenLibrary("mcp.library", 0);
        ch.ep = endpoint(ch.port, 0, hi, "hi");
        CloseLibrary(mine);                         /* lets go of the library, endpoint running */
        mine = NULL;
        ch.ready = 1;
        Wait(SIGBREAKF_CTRL_F);                     /* lives on until told */
        break;
    case C_PROVIDER_HOLDS: {
        BYTE sig = AllocSignal(-1);
        mcp_pcall *c = NULL;
        McpProvSetWake(ch.s, &ch.gen, FindTask(NULL), 1UL << sig);
        ch.ready = 1;
        while (!c) { c = McpProvTake(ch.s, &ch.gen); if (!c) Wait(1UL << sig); }
        ch.held = 1;                                /* takes the call and never answers */
        Wait(0);                                    /* removed from outside while it waits here */
        break;
    }
    case C_CLIENT:
        ch.rc = McpCallRun(ch.call, "tools/call", "held", NULL);
        ch.elapsed = (ULONG)McpCallQuery(ch.call, MCPQC_ELAPSED);
        ch.status = (ULONG)McpCallQuery(ch.call, MCPQC_STATUS);
        ch.kind = (ULONG)McpCallQuery(ch.call, MCPQC_KIND);
        break;
    case C_CALL_AND_END:
        mine = OpenLibrary("mcp.library", 0);
        ch.call = call_to(8794, 5000);              /* never disposed */
        break;
    }
    (void)mine;
    Forbid();
    ch.done = 1;
}

static struct Task *spawn(int what)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)child }, { NP_Name, (IPTR)"lifetest child" }, { NP_StackSize, 20000 }, { TAG_DONE, 0 } };
    ch.what = what; ch.ready = ch.done = ch.held = 0; ch.task = NULL;
    return (struct Task *)CreateNewProc(t);
}
static int until(volatile int *flag, int ticks) { int i; for (i = 0; i < ticks && !*flag; i++) Delay(1); return *flag; }

int main(int argc, char **argv)
{
    APTR e1 = NULL, e2 = NULL;
    int remove_ok = !(argc > 1 && !strcmp(argv[1], "noremove"));   /* skip the task removed from outside */
    mcp_session *s;
    ULONG before, unloaded_free;
    int i;

    printf("info lifetest\n");                     /* stdout's buffer exists before the first reading */
    fflush(stdout);
    unloaded_free = (ULONG)AvailMem(MEMF_ANY);
    if (loaded()) { printf("mcp.library is loaded already: the test needs it alone\n"); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    CHECK(Q(MCPQ_REVISION) >= 5, "revision 5 or later");
    printf("info task.resource hook: %s\n", Q(MCPQ_HOOKED) ? "yes" : "no (FindTaskByPID at expunge only)");
    CHECK(Q(MCPQ_WHY) == MCPW_OPENERS, "held only by this program's open (why %lu)", (unsigned long)Q(MCPQ_WHY));

    /* 1. A task opens and ends without closing: its open is recovered. */
    before = Q(MCPQ_RECOVERED);
    spawn(C_OPEN_AND_END); until(&ch.done, 200); Delay(10);
    try_expunge();                                  /* also the path without the hook */
    CHECK(McpLibBase->lib_OpenCnt == 1 && Q(MCPQ_RECOVERED) == before + 1, "an opener ended without closing: its open taken off (count %d)",
          McpLibBase->lib_OpenCnt);

    /* 2. A task makes an endpoint and ends: the endpoint is orphaned, stops, is freed. */
    ch.port = 8791;
    spawn(C_ENDPOINT_AND_END); until(&ch.done, 300); Delay(25);
    CHECK(ch.ep != NULL, "its endpoint was running");
    CHECK(Q(MCPQ_HOLDS) == 1 && (Q(MCPQ_WHY) & (MCPW_ORPHANS | MCPW_ENDPOINTS)), "until reclaimed it holds the library, and says so (why %lu)",
          (unsigned long)Q(MCPQ_WHY));
    for (i = 0; i < 20 && Q(MCPQ_HOLDS); i++) { try_expunge(); Delay(5); }
    CHECK(Q(MCPQ_HOLDS) == 0 && Q(MCPQ_RECLAIMED) == 1 && Q(MCPQ_ORPHANS) == 0, "its creator gone: the endpoint stopped and was freed");
    CHECK(Q(MCPQ_WHY) == MCPW_OPENERS, "nothing but this program's open (why %lu)", (unsigned long)Q(MCPQ_WHY));

    /* 3. A task makes an endpoint and lets go of the library, still alive. */
    ch.port = 8792;
    spawn(C_ENDPOINT_AND_LETGO); until(&ch.ready, 300); Delay(25);
    for (i = 0; i < 20 && Q(MCPQ_HOLDS); i++) { try_expunge(); Delay(5); }
    CHECK(Q(MCPQ_HOLDS) == 0 && Q(MCPQ_RECLAIMED) == 2, "its creator closed its last open: the endpoint freed, the creator still alive");
    Signal(ch.task, SIGBREAKF_CTRL_F); until(&ch.done, 200);

    /* 4. A provider takes a call and is removed while it holds it. */
    e1 = remove_ok ? endpoint(8793, 1, NULL, NULL) : NULL;
    {
        const char *why = NULL;
        struct TagItem t[] = { { MCPS_Name, (IPTR)"holder" }, { MCPS_Tools, (IPTR)ptool }, { MCPS_ToolCount, 1 },
                               { MCPS_Error, (IPTR)&why }, { TAG_DONE, 0 } };
        s = e1 ? McpEpSessionOpen(e1, t) : NULL;
        if (remove_ok) CHECK(s != NULL, "a session opened%s%s", why ? ": " : "", why ? why : "");
    }
    if (s) {
        struct Task *p, *k;
        static struct { mcp_session *s; } keep;
        ch.s = s; McpEpSessionGen(s, &ch.gen);
        keep.s = s;
        p = spawn(C_PROVIDER_HOLDS); until(&ch.ready, 200);
        {
            /* The provider child has read its job; the client child (sharing this program's base)
             * gets its own job in the same fields: the provider only reads s and gen and writes held. */
            APTR c = call_to(8793, 20000);
            struct TagItem t[] = { { NP_Entry, (IPTR)child }, { NP_Name, (IPTR)"lifetest client" }, { NP_StackSize, 20000 }, { TAG_DONE, 0 } };
            ch.call = c; ch.port = 8793; ch.what = C_CLIENT; ch.done = 0;
            k = (struct Task *)CreateNewProc(t);
            until(&ch.held, 300);
            CHECK(ch.held, "the provider took the call and holds it");
            CHECK(Q(MCPQ_RUNNING) == 1 && (Q(MCPQ_WHY) & MCPW_RUNNING), "a call runs: an expunge would be refused for it");
            Forbid();
            RemTask(p);                             /* removed while it waits in Wait() */
            Permit();
            until(&ch.done, 400);
            CHECK(ch.done && ch.rc == MCPR_OK && ch.kind == 2 && ch.elapsed < 6000,
                  "the waiting client is told at once that the provider went (outcome %ld, kind %lu, HTTP %lu, %lu ms)",
                  (long)ch.rc, (unsigned long)ch.kind, (unsigned long)ch.status, (unsigned long)ch.elapsed);
            CHECK(Q(MCPQ_RUNNING) == 0, "no call runs any more");
            McpCallDispose(c);
            (void)k;
        }
        Delay(10);
        CHECK(McpEpSessionQuery(keep.s, MCPX_PINNED) == 1 && (Q(MCPQ_WHY) & MCPW_PINNED),
              "what the dead provider held stays: pinned, quarantined, not proven (why %lu)", (unsigned long)Q(MCPQ_WHY));
        CHECK(McpEpStop(e1) == 0 && McpEpDispose(e1) == 0, "its endpoint cannot be disposed meanwhile");
        McpEpSessionGone(keep.s, 1);                /* the endpoint's owner proves it */
        CHECK(McpEpSessionQuery(keep.s, MCPX_PINNED) == 0, "proven ended by the endpoint's owner: no longer pinned");
        CHECK(McpEpDispose(e1) == 1, "then disposed");
        e1 = NULL;
    }

    /* 5. A call never disposed by a task that ended. */
    before = Q(MCPQ_CALLS);
    spawn(C_CALL_AND_END); until(&ch.done, 200); Delay(10);
    try_expunge();
    CHECK(Q(MCPQ_CALLS) == before + 1 && McpLibBase->lib_OpenCnt == 1, "its call block stays until the unload; its open was taken off");

    /* 6. Everything let go: the library unloads, and loads again. */
    if (e2) McpEpDispose(e2);
    CHECK(Q(MCPQ_WHY) == MCPW_OPENERS, "at the end only this program's open (why %lu)", (unsigned long)Q(MCPQ_WHY));
    printf("info recovered opens %lu, reclaimed endpoints %lu, calls left %lu\n", (unsigned long)Q(MCPQ_RECOVERED),
           (unsigned long)Q(MCPQ_RECLAIMED), (unsigned long)Q(MCPQ_CALLS));
    CloseLibrary(McpLibBase);
    try_expunge();
    CHECK(loaded() == NULL, "closed: the library unloaded, with everything");
    McpLibBase = OpenLibrary("mcp.library", 0);
    CHECK(McpLibBase && Q(MCPQ_OPENS) == 1 && Q(MCPQ_RECOVERED) == 0 && Q(MCPQ_CALLS) == 0, "loaded again, fresh");
    if (McpLibBase) CloseLibrary(McpLibBase);
    try_expunge();
    CHECK(loaded() == NULL, "unloaded again");
    printf("info free memory, before the first load minus after the last unload: %ld bytes\n",
           (long)unloaded_free - (long)AvailMem(MEMF_ANY));
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
