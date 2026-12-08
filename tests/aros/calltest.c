/* L4 of ISSUE-0012: a client call through mcp.library, cancelled from another task.
 * A client program only: it creates no endpoint. Needs an mcpserver with test_sleep exposed
 * on 127.0.0.1:8765 (call.script). Checks the ownership of a call, cancellation by turn, and
 * the races of answer, timeout and cancel: a cancel returns 1 exactly when the outcome is
 * CANCELLED, and every run has one outcome. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct Library *McpLibBase;
static int fails;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)

static APTR make(long timeout)
{
    const char *why = NULL;
    struct TagItem t[] = { { MCPC_Port, 8765 }, { MCPC_TimeoutMs, (IPTR)timeout }, { MCPC_Name, (IPTR)"calltest" },
                           { MCPC_Answer, 8192 }, { MCPC_Nodes, 512 }, { MCPC_List, 8192 }, { MCPC_ListNodes, 512 },
                           { MCPC_Error, (IPTR)&why }, { TAG_DONE, 0 } };
    APTR c = McpCallCreate(t);
    if (!c) printf("info create: %s\n", why ? why : "?");
    return c;
}

/* ---- another task that acts on a call ---- */
enum { A_CANCEL, A_CANCEL_OLD, A_RUN, A_DISPOSE };
static struct {
    APTR call;
    int action, ticks;
    uint64_t old;
    volatile LONG result;
    volatile int done;
} other;

static void other_entry(void)
{
    uint64_t turn = 0;
    int i;
    for (i = 0; i < 500 && !McpCallQuery(other.call, MCPQC_RUNNING); i++) Delay(1);
    /* The turn seen running is the one named: read late, an idle call would give the next
     * turn, and the cancel would be for the run after (cancel ahead), not this one. */
    McpCallTurn(other.call, &turn);
    if (other.ticks) Delay(other.ticks);
    switch (other.action) {
    case A_CANCEL: other.result = McpCallCancel(other.call, &turn); break;
    case A_CANCEL_OLD: other.result = McpCallCancel(other.call, &other.old); break;
    case A_RUN: other.result = McpCallRun(other.call, "server/discover", NULL, NULL); break;
    case A_DISPOSE: other.result = McpCallDispose(other.call); break;
    }
    Forbid();
    other.done = 1;
}

static void start_other(APTR c, int action, int ticks)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)other_entry }, { NP_Name, (IPTR)"calltest other" }, { NP_StackSize, 16384 }, { TAG_DONE, 0 } };
    other.call = c; other.action = action; other.ticks = ticks; other.result = -1; other.done = 0;
    if (!CreateNewProc(t)) other.done = 1;
}
static void wait_other(void) { int i; for (i = 0; i < 500 && !other.done; i++) Delay(1); }

#ifdef MCP_TEST_CALL_LIFETIME
static APTR gated_call;
static struct Task *gate_owner;
static volatile struct Task *gate_runner;
static volatile LONG gate_outcome;
static volatile int gate_stage;

static void call_gate(int after_decision)
{
    gate_runner = FindTask(NULL);
    SetSignal(0, SIGBREAKF_CTRL_F);
    gate_stage = after_decision + 1;
    Signal(gate_owner, SIGBREAKF_CTRL_F);
    Wait(SIGBREAKF_CTRL_F);
}

static void gated_entry(void)
{
    gate_outcome = McpCallRun(gated_call, "server/discover", NULL, NULL);
    Forbid();
    gate_stage = 3;
    Signal(gate_owner, SIGBREAKF_CTRL_F);
}

static void check_cleanup(int cancel_setup)
{
    struct TagItem tags[] = {
        { MCPC_TestGate, (IPTR)call_gate }, { MCPC_Era, MCPC_ERA_MODERN }, { TAG_DONE, 0 }
    };
    struct TagItem process[] = {
        { NP_Entry, (IPTR)gated_entry }, { NP_Name, (IPTR)"call lifetime" },
        { NP_StackSize, 16384 }, { TAG_DONE, 0 }
    };
    uint64_t turn;
    const char *text;
    ULONG len;
    LONG expected = cancel_setup ? MCPR_CANCELLED : MCPR_OK;

    gated_call = McpCallCreate(tags);
    CHECK(gated_call, "create lifetime fixture");
    if (!gated_call) return;
    gate_owner = FindTask(NULL);
    gate_stage = 0;
    SetSignal(0, SIGBREAKF_CTRL_F);
    if (!CreateNewProc(process)) {
        CHECK(0, "create lifetime runner");
        McpCallDispose(gated_call);
        return;
    }
    while (gate_stage < 1) Wait(SIGBREAKF_CTRL_F);
    CHECK(McpCallTurn(gated_call, &turn) && turn == 1, "setup has current turn");
    if (cancel_setup) CHECK(McpCallCancel(gated_call, &turn), "cancel in setup");
    Signal((struct Task *)gate_runner, SIGBREAKF_CTRL_F);
    while (gate_stage < 2) Wait(SIGBREAKF_CTRL_F);
    CHECK(McpCallQuery(gated_call, MCPQC_OUTCOME) == (IPTR)expected, "terminal outcome before cleanup");
    CHECK(McpCallQuery(gated_call, MCPQC_RUNNING) == 1 &&
          (McpQuery(McpLibBase, MCPQ_WHY) & MCPW_RUNNING), "cleanup still pins runner and expunge");
    CHECK(McpCallTurn(gated_call, &turn) && turn == 1 &&
          !McpCallCancel(gated_call, &turn), "terminal turn cannot be cancelled again");
    CHECK(!McpCallAnswer(gated_call, &text, &len), "no borrowed answer during cleanup");
    CHECK(McpCallRun(gated_call, "server/discover", NULL, NULL) == MCPR_BUSY, "cannot reuse before cleanup");
    CHECK(!McpCallDispose(gated_call), "cannot dispose before cleanup");
    Signal((struct Task *)gate_runner, SIGBREAKF_CTRL_F);
    while (gate_stage < 3) Wait(SIGBREAKF_CTRL_F);
    CHECK(gate_outcome == expected && !McpCallQuery(gated_call, MCPQC_RUNNING) &&
          McpCallDispose(gated_call), "returned outcome and disposal after cleanup");
}
#endif

int main(void)
{
    APTR c, q;
    uint64_t turn, before;
    const char *text;
    ULONG len;
    LONG rc;
    int i, seen[2], consistent, other_outcomes;
    long rounds[5];
    int k_ok;

    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    CHECK(McpQuery(McpLibBase, MCPQ_REVISION) >= 4, "revision 4 or later");
    before = McpQuery(McpLibBase, MCPQ_HOLDS);
    c = make(10000);
    CHECK(c != NULL, "a call created");
    CHECK(McpQuery(McpLibBase, MCPQ_HOLDS) == before, "a call is no hold on the library, and this program has no endpoint");
    if (!c) return 20;
    CHECK(McpCallTurn(c, &turn) && turn == 1, "the next turn is 1");

    rc = McpCallRun(c, "server/discover", NULL, NULL);
    CHECK(rc == MCPR_OK && McpCallQuery(c, MCPQC_KIND) == 1 && McpCallQuery(c, MCPQC_EFFECT) == MCPF_DONE, "discover: a result, effect done");
    CHECK(McpCallAnswer(c, &text, &len) && len > 10 && !strncmp(text, "{", 1), "the answer is the call's until its next run");
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":0}");
    CHECK(rc == MCPR_OK && McpCallQuery(c, MCPQC_KIND) == 1, "a tool called, its schema looked up first");

    /* Cancelled by another task while the tool runs. */
    start_other(c, A_CANCEL, 10);
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":5000}");
    wait_other();
    CHECK(other.result == 1 && rc == MCPR_CANCELLED, "cancelled from another task (cancel %ld, outcome %ld)", (long)other.result, (long)rc);
    CHECK(McpCallQuery(c, MCPQC_ELAPSED) < 1500 && McpCallQuery(c, MCPQC_EFFECT) == MCPF_UNKNOWN,
          "ended at once (%lu ms), effect unknown", (unsigned long)McpCallQuery(c, MCPQC_ELAPSED));
    CHECK(!McpCallAnswer(c, &text, &len), "a cancelled run gives no answer");

    /* Cancelled before it began: nothing is sent. */
    McpCallTurn(c, &turn);
    CHECK(McpCallCancel(c, &turn) == 1, "the next turn cancelled ahead");
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":5000}");
    CHECK(rc == MCPR_CANCELLED && McpCallQuery(c, MCPQC_EFFECT) == MCPF_NONE, "that run ends before sending, effect none");
    rc = McpCallRun(c, "server/discover", NULL, NULL);
    CHECK(rc == MCPR_OK, "the turn after it is not affected");

    /* Too late, and the wrong turn. */
    McpCallTurn(c, &before);
    before--;                               /* the run just done */
    CHECK(McpCallCancel(c, &before) == 0 && McpCallQuery(c, MCPQC_OUTCOME) == MCPR_OK, "a cancel after the run: refused, outcome kept");
    other.old = before;
    start_other(c, A_CANCEL_OLD, 5);
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":400}");
    wait_other();
    CHECK(other.result == 0 && rc == MCPR_OK, "an old turn cancelled during a new run: nothing happens");

    /* One owner at a time. */
    start_other(c, A_RUN, 5);
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":600}");
    wait_other();
    CHECK(other.result == MCPR_BUSY && rc == MCPR_OK, "a second runner refused while the first runs");
    start_other(c, A_DISPOSE, 5);
    rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":600}");
    wait_other();
    CHECK(other.result == 0 && rc == MCPR_OK, "dispose refused while it runs");

    /* Race: answer against cancel. How long a run of the tool takes here is measured first
     * (it differs by far between hosted and an emulated 68030); the cancels then come from 0
     * to 1.5 times that after the run is seen running. Each run has one outcome; cancel says 1
     * exactly when it is CANCELLED. */
    {
        int span;
        McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":60}");
        span = (int)McpCallQuery(c, MCPQC_ELAPSED) * 3 / 2 / 20 + 1;     /* ticks */
        printf("info a run of the tool takes %lu ms; cancels over 0 to %d ticks\n",
               (unsigned long)McpCallQuery(c, MCPQC_ELAPSED), span);
        seen[0] = seen[1] = 0; consistent = 1; other_outcomes = 0;
        for (i = 0; i < 40; i++) {
            start_other(c, A_CANCEL, i * span / 39);
            rc = McpCallRun(c, "tools/call", "test_sleep", "{\"ms\":60}");
            wait_other();
            if (rc == MCPR_OK) seen[0]++; else if (rc == MCPR_CANCELLED) seen[1]++; else other_outcomes++;
            if ((other.result == 1) != (rc == MCPR_CANCELLED)) consistent = 0;
        }
    }
    printf("info answer against cancel: %d answered, %d cancelled, %d other\n", seen[0], seen[1], other_outcomes);
    CHECK(consistent && !other_outcomes, "answer against cancel: one outcome each, cancel = 1 exactly when cancelled");
    CHECK(seen[0] && seen[1], "both sides of the race were seen");
    /* Race: timeout against cancel, around a 300 ms deadline: the cancel 8 to 19 ticks after the
     * run was seen running. */
    q = make(300);
    seen[0] = seen[1] = 0; consistent = 1; other_outcomes = 0;
    for (i = 0; q && i < 40; i++) {
        start_other(q, A_CANCEL, 8 + i % 12);
        rc = McpCallRun(q, "tools/call", "test_sleep", "{\"ms\":2000}");
        wait_other();
        if (rc == MCPR_TIMEOUT) seen[0]++; else if (rc == MCPR_CANCELLED) seen[1]++; else other_outcomes++;
        if ((other.result == 1) != (rc == MCPR_CANCELLED)) consistent = 0;
    }
    printf("info timeout against cancel: %d timed out, %d cancelled, %d other\n", seen[0], seen[1], other_outcomes);
    CHECK(consistent && !other_outcomes, "timeout against cancel: one outcome each, cancel = 1 exactly when cancelled");
    CHECK(McpCallDispose(q) == 1, "that call disposed");

    /* No server: nothing sent, effect none. */
    {
        struct TagItem t[] = { { MCPC_Port, 1 }, { MCPC_TimeoutMs, 3000 }, { MCPC_List, 0 }, { TAG_DONE, 0 } };
        APTR n = McpCallCreate(t);
        rc = n ? McpCallRun(n, "server/discover", NULL, NULL) : -1;
        CHECK(rc == MCPR_CONNECT && McpCallQuery(n, MCPQC_EFFECT) == MCPF_NONE, "refused connection: effect none");
        McpCallDispose(n);
    }

    /* Memory: rounds of create, call, dispose. The TCP stack grows now and then by itself
     * (16 648 and 135 168 bytes seen in calls-only controls); a leak would show in every round. */
    for (i = 0; i < 5; i++) {
        long b4;
        int k;
        Delay(20);
        b4 = (long)AvailMem(MEMF_ANY);
        for (k = 0; k < 10; k++) {
            APTR m = make(5000);
            if (!m || McpCallRun(m, "server/discover", NULL, NULL) != MCPR_OK || !McpCallDispose(m)) fails++;
        }
        Delay(20);
        rounds[i] = (long)AvailMem(MEMF_ANY) - b4;
    }
    printf("info memory per round of 10: %ld %ld %ld %ld %ld\n", rounds[0], rounds[1], rounds[2], rounds[3], rounds[4]);
    for (k_ok = 0, i = 1; i < 5; i++) if (rounds[i] > -80 && rounds[i] < 80) k_ok++;
    CHECK(k_ok >= 3, "after a warm-up round, most rounds keep less than 8 bytes a cycle (%d of 4)", k_ok);

    CHECK(McpCallDispose(c) == 1, "disposed");
#ifdef MCP_TEST_CALL_LIFETIME
    check_cleanup(0);
    check_cleanup(1);
#endif
    CloseLibrary(McpLibBase);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
