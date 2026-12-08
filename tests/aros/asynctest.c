/* Stage B native consumer. The owner handles inbound provider loans and
 * outbound completions. Only mcp.library creates execution tasks. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <devices/timer.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <stdio.h>
#include <string.h>

struct Library *McpLibBase;
struct Device *TimerBase;
static int failures;
static ULONG wake;

#define CHECK(test) do { \
    int passed = !!(test); \
    printf("%s %s\n", passed ? "ok" : "FAIL", #test); \
    if (!passed) failures++; \
} while (0)

static ULONG ms(void)
{
    struct timeval t;
    GetUpTime(&t);
    return (ULONG)t.tv_sec * 1000u + (ULONG)t.tv_usec / 1000u;
}

static APTR peer(ULONG port, ULONG mask)
{
    const char *why = NULL;
    struct TagItem tags[] = {
        { MCPA_AsyncWake, mask }, { MCPC_Error, (IPTR)&why }, { MCPC_Era, MCPC_ERA_MODERN },
        { MCPC_Port, port }, { MCPC_TimeoutMs, 10000 }, { MCPC_Request, 2048 },
        { MCPC_Answer, 8192 }, { MCPC_List, 8192 }, { MCPC_Nodes, 256 },
        { MCPC_ListNodes, 256 }, { TAG_DONE, 0 }
    };
    APTR a = McpAsyncCreate(tags);
    if (!a && why) printf("create: %s\n", why);
    return a;
}

static int get(APTR a, struct McpAsyncResult *out)
{
    int i;
    for (i = 0; i < 550; i++) {
        if (McpAsyncTake(a, out)) return 1;
        Delay(1);
    }
    return 0;
}

static void drain_close(APTR a)
{
    struct McpAsyncResult result;
    int i;
    if (!a) return;
    for (i = 0; i < 550; i++) {
        if (McpAsyncClose(a) == 1) return;
        if (McpAsyncTake(a, &result)) McpAsyncRelease(a, &result.id);
        Delay(1);
    }
    CHECK(0 && "context quiesced");
}

static mcp_node nodes[2][8];
static mcp_tool tools[2] = {
    { "parent", NULL, "Calls a configured peer", "{\"type\":\"object\"}", nodes[0], 8, 1, 1, NULL, NULL, {0, 0, 0} },
    { "independent", NULL, "Succeeds independently", "{\"type\":\"object\"}", nodes[1], 8, 1, 1, NULL, NULL, {0, 0, 0} }
};

static mcp_pcall *get_loan(mcp_session *session, uint64_t generation)
{
    int i;
    for (i = 0; i < 500; i++) {
        mcp_pcall *loan = McpProvTake(session, &generation);
        if (loan) return loan;
        Delay(1);
    }
    return NULL;
}

static int answer(mcp_pcall *loan, const char *value)
{
    uint64_t serial = loan->serial;
    ULONG len = (ULONG)strlen(value);
    if (len > loan->cap) return 0;
    memcpy(loan->buf, value, len);
    return McpProvAnswer(loan, &serial, len, 0);
}

static void compose(APTR child, APTR stalled)
{
    struct TagItem ep_tags[] = {
        { MCPA_Port, 8766 }, { MCPA_Small, TRUE }, { MCPA_Sessions, 1 },
        { MCPA_SessionCalls, 2 }, { MCPA_CallBytes, 512 }, { TAG_DONE, 0 }
    };
    const char *why = NULL;
    struct TagItem session_tags[] = {
        { MCPS_Name, (IPTR)"async-native" }, { MCPS_Tools, (IPTR)tools },
        { MCPS_ToolCount, 2 }, { MCPS_Error, (IPTR)&why }, { TAG_DONE, 0 }
    };
    const struct McpAsyncRequest parent = { "tools/call", "parent", "{}", 0 };
    const struct McpAsyncRequest independent = { "tools/call", "independent", "{}", 0 };
    const struct McpAsyncRequest discover = { "server/discover", NULL, NULL, 0 };
    const struct McpAsyncRequest sleep = { "tools/call", "test_sleep", "{\"ms\":5000}", 0 };
    APTR ep = McpEpCreate(ep_tags), inbound = NULL, other = NULL;
    mcp_session *session = NULL;
    mcp_pcall *loan = NULL, *second = NULL;
    uint64_t generation = 0, parent_id = 0, child_id = 0, other_id = 0, stalled_id = 0;
    struct McpAsyncResult result;
    ULONG begin = ms();
    int completed_child = 0, completed_other = 0;

    CHECK(ep);
    if (!ep) return;
    why = McpEpStart(ep);
    CHECK(!why);
    if (why) { printf("endpoint: %s\n", why); goto out; }
    session = McpEpSessionOpen(ep, session_tags);
    CHECK(session && McpEpSessionGen(session, &generation));
    if (!session) { printf("session: %s\n", why ? why : "unknown"); goto out; }
    if (!generation) goto out;
    CHECK(McpProvSetWake(session, &generation, FindTask(NULL), wake));
    inbound = peer(8766, wake);
    other = peer(8766, wake);
    CHECK(inbound && other);
    if (!inbound || !other) goto out;

    CHECK(McpAsyncSubmit(stalled, &sleep, &stalled_id) == MCPR_OK);
    CHECK(McpAsyncSubmit(inbound, &parent, &parent_id) == MCPR_OK);
    loan = get_loan(session, generation);
    CHECK(loan && !strcmp(loan->tool->name, "parent"));
    if (!loan) goto out;

    CHECK(McpAsyncSubmit(child, &discover, &child_id) == MCPR_OK);
    CHECK(McpAsyncSubmit(other, &independent, &other_id) == MCPR_OK);
    second = get_loan(session, generation);
    CHECK(second && !strcmp(second->tool->name, "independent"));
    if (second) CHECK(answer(second, "\"independent\""));
    while ((!completed_child || !completed_other) && ms() - begin < 4500) {
        if (McpAsyncTake(child, &result)) {
            CHECK(result.id == child_id && result.outcome == MCPR_OK && result.effect == MCPF_DONE);
            CHECK(McpAsyncRelease(child, &result.id));
            completed_child = 1;
        }
        if (McpAsyncTake(other, &result)) {
            CHECK(result.id == other_id && result.outcome == MCPR_OK &&
                  result.text && strstr(result.text, "independent"));
            CHECK(McpAsyncRelease(other, &result.id));
            completed_other = 1;
        }
        if (!completed_child || !completed_other) Delay(1);
    }
    CHECK(completed_child && completed_other && !McpAsyncTake(stalled, &result));
    CHECK(answer(loan, completed_child ? "\"child answered\"" : "\"child failed\""));
    loan = NULL;
    CHECK(get(inbound, &result) && result.id == parent_id && result.outcome == MCPR_OK &&
          result.text && strstr(result.text, "child answered"));
    CHECK(McpAsyncRelease(inbound, &result.id));
    printf("composition ms %lu\n", (unsigned long)(ms() - begin));

    /* Have proof of send before cancelling a second parent. Return its loan
     * after the local terminal result to exercise late provider completion. */
    CHECK(McpAsyncSubmit(inbound, &parent, &parent_id) == MCPR_OK);
    loan = get_loan(session, generation);
    CHECK(loan && McpAsyncCancel(inbound, &parent_id) && !McpAsyncCancel(inbound, &parent_id));
    CHECK(get(inbound, &result) && result.id == parent_id && result.outcome == MCPR_CANCELLED &&
          result.effect == MCPF_UNKNOWN && !result.text);
    CHECK(McpAsyncRelease(inbound, &result.id));
    if (loan) { answer(loan, "\"late\""); loan = NULL; }
    CHECK(!McpAsyncTake(inbound, &result));

out:
    if (loan) answer(loan, "\"aborted\"");
    drain_close(other);
    drain_close(inbound);
    if (session) {
        McpProvSetWake(session, &generation, NULL, 0);
        McpProvClose(session, &generation);
    }
    McpEpStop(ep);
    CHECK(McpEpDispose(ep));
}

static void ordered_sample(ULONG *samples, int i, ULONG elapsed)
{
    while (i && elapsed < samples[i - 1]) {
        samples[i] = samples[i - 1];
        i--;
    }
    samples[i] = elapsed;
}

static void measure(APTR async)
{
    const struct McpAsyncRequest request = { "server/discover", NULL, NULL, 0 };
    struct TagItem tags[] = {
        { MCPC_Era, MCPC_ERA_MODERN }, { MCPC_Request, 2048 }, { MCPC_Answer, 8192 },
        { MCPC_List, 8192 }, { MCPC_Nodes, 256 }, { MCPC_ListNodes, 256 },
        { TAG_DONE, 0 }
    };
    APTR sync = McpCallCreate(tags);
    struct McpAsyncResult result;
    ULONG sync_ms[20], async_ms[20];
    uint64_t id;
    int i;
    if (!sync) { CHECK(sync); return; }
    for (i = 0; i < 20; i++) {
        ULONG start = ms();
        if (McpCallRun(sync, request.method, NULL, NULL) != MCPR_OK) break;
        ordered_sample(sync_ms, i, ms() - start);
        SetSignal(0, wake);
        start = ms();
        if (McpAsyncSubmit(async, &request, &id) != MCPR_OK) break;
        Wait(wake);
        if (!get(async, &result) || result.id != id || result.outcome != MCPR_OK ||
            !McpAsyncRelease(async, &id)) break;
        ordered_sample(async_ms, i, ms() - start);
    }
    CHECK(i == 20);
    if (i == 20)
        printf("20 sync/async calls p50/p95 ms: %lu/%lu and %lu/%lu\n",
               (unsigned long)sync_ms[9], (unsigned long)sync_ms[18],
               (unsigned long)async_ms[9], (unsigned long)async_ms[18]);
    McpCallDispose(sync);
}

static int loaded(void)
{
    int result;
    Forbid();
    result = FindName(&SysBase->LibList, "mcp.library") != NULL;
    Permit();
    return result;
}

int main(void)
{
    const struct McpAsyncRequest discover = { "server/discover", NULL, NULL, 0 };
    const struct McpAsyncRequest quick = { "tools/call", "test_sleep", "{\"ms\":1000}", 1 };
    struct McpAsyncResult result;
    struct MsgPort *port;
    struct timerequest *timer;
    APTR a, stalled;
    uint64_t id = 0, stale = 0;
    BYTE bit;
    ULONG before, begin, allocated;
    int i, submitted, cancelled, duplicate;

    McpLibBase = OpenLibrary("mcp.library", 0);
    if (!McpLibBase || McpQuery(McpLibBase, MCPQ_REVISION) < 7) return 20;
    allocated = FindTask(NULL)->tc_SigAlloc;
    bit = AllocSignal(-1);
    if (bit < 0) return 20;
    wake = 1UL << bit;
    port = CreateMsgPort();
    timer = port ? (struct timerequest *)CreateIORequest(port, sizeof *timer) : NULL;
    if (!timer || OpenDevice("timer.device", UNIT_VBLANK, (struct IORequest *)timer, 0)) return 20;
    TimerBase = timer->tr_node.io_Device;
    CHECK(!peer(8765, 0));
    before = AvailMem(MEMF_ANY);
    a = peer(8765, wake);
    stalled = peer(8767, wake);
    CHECK(a && stalled);
    if (!a || !stalled) goto out;
    CHECK(McpQuery(McpLibBase, MCPQ_ASYNC) == 2 && (McpQuery(McpLibBase, MCPQ_WHY) & MCPW_ASYNC));
    printf("two contexts AvailMem delta %ld\n", (long)(before - AvailMem(MEMF_ANY)));

    SetSignal(0, wake);
    begin = ms();
    CHECK(McpAsyncSubmit(a, &discover, &id) == MCPR_OK);
    CHECK(McpAsyncSubmit(a, &discover, &stale) == MCPR_BUSY);
    /* Wait on customer-owned signal once. A watchdog in the bench catches a lost wake. */
    Wait(wake);
    CHECK(get(a, &result) && result.id == id && result.outcome == MCPR_OK && result.text && result.length);
    CHECK(!McpAsyncTake(a, &result));
    CHECK(McpAsyncSubmit(a, &discover, &stale) == MCPR_BUSY);
    stale = id + 1;
    CHECK(!McpAsyncRelease(a, &stale) && McpAsyncRelease(a, &id));
    printf("first async result ms %lu\n", (unsigned long)(ms() - begin));

    CHECK(McpAsyncSubmit(stalled, &quick, &id) == MCPR_OK);
    CHECK(get(stalled, &result) && result.id == id && result.outcome == MCPR_TIMEOUT);
    CHECK(McpAsyncRelease(stalled, &id));
    Forbid();
    submitted = McpAsyncSubmit(a, &discover, &id);
    cancelled = submitted == MCPR_OK && McpAsyncCancel(a, &id);
    duplicate = submitted == MCPR_OK && McpAsyncCancel(a, &id);
    Permit();
    CHECK(submitted == MCPR_OK && cancelled && !duplicate);
    CHECK(get(a, &result) && result.id == id && result.outcome == MCPR_CANCELLED && result.effect == MCPF_NONE);
    CHECK(McpAsyncRelease(a, &id));
    compose(a, stalled);
    measure(a);

    CHECK(McpAsyncSubmit(a, &discover, &id) == MCPR_OK && get(a, &result));
    RemLibrary(McpLibBase);
    CHECK(loaded() && (McpQuery(McpLibBase, MCPQ_WHY) & MCPW_ASYNC));
    CHECK(!McpAsyncClose(a) && McpAsyncSubmit(a, &discover, &stale) == MCPR_CLOSED);
    CHECK(McpAsyncRelease(a, &id));

out:
    drain_close(stalled);
    drain_close(a);
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 20; i++) {
        APTR cycle = peer(8765, wake);
        CHECK(cycle != NULL);
        drain_close(cycle);
    }
    printf("twenty idle context cycles AvailMem delta %ld\n", (long)(before - AvailMem(MEMF_ANY)));
    CHECK(McpQuery(McpLibBase, MCPQ_ASYNC) == 0 && !(McpQuery(McpLibBase, MCPQ_WHY) & MCPW_ASYNC));
    CloseDevice((struct IORequest *)timer);
    DeleteIORequest((struct IORequest *)timer);
    DeleteMsgPort(port);
    FreeSignal(bit);
    CHECK(FindTask(NULL)->tc_SigAlloc == allocated);
    CloseLibrary(McpLibBase);
    CHECK(!loaded());
    printf("%s: %d failed\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 10 : 0;
}
