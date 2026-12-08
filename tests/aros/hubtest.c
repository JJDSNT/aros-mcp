#define MCP_VIA_LIB
#include "../../src/lib/mcplib_hub.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

struct Library *McpLibBase;
static int fails;
static ULONG wake;
static char payload[8193];

#define CHECK(test) do { \
    int ok = !!(test); \
    printf("%s %s\n", ok ? "ok" : "FAIL", #test); \
    if (!ok) fails++; \
} while (0)

static LONG state(APTR hub, ULONG id, struct McpHubInfo *info)
{
    return McpHubInfo(hub, id, info) == 1 ? info->peer.state : -1;
}

static int await(APTR hub, ULONG id, LONG wanted)
{
    struct McpHubInfo info;
    int i;
    for (i = 0; i < 500; i++) {
        LONG found = id ? state(hub, id, &info) : McpHubInfo(hub, 0, &info);
        if (found == wanted) return 1;
        if (found < 0 && wanted != -1) break;
        Delay(1);
    }
    return 0;
}

static LONG add_with_timeout(APTR hub, const char *name, uint16_t port, const char *token, int callers, long timeout)
{
    mcp_hub_server s = {0};
    const char *why;
    LONG id;
    s.name = name;
    s.ip = 0x7f000001UL;
    s.port = port;
    s.callers = callers;
    s.answer = 8192;
    s.token = token;
    s.lab = !!token;
    s.era = MCP_HUB_ERA_MODERN;
    s.timeout_ms = timeout;
    id = McpHubAdd(hub, &s, &why);
    if (id < 0 && why) printf("add: %s\n", why);
    return id;
}

static LONG add(APTR hub, const char *name, uint16_t port, const char *token, int callers)
{
    return add_with_timeout(hub, name, port, token, callers, 5000);
}

static LONG take(APTR hub, struct McpHubResult *result, ULONG cap)
{
    struct McpHubBuffer b = { payload, cap, 0, 0 };
    int i;
    for (i = 0; i < 500; i++) {
        LONG r = McpHubTake(hub, result, &b);
        if (r != 0) {
            if (r == 1 && b.length < sizeof payload) payload[b.length] = 0;
            return r;
        }
        Delay(1);
    }
    return 0;
}

static void drain_close(APTR hub)
{
    struct McpHubResult result;
    int i;
    for (i = 0; i < 500; i++) {
        struct McpHubBuffer b = { payload, sizeof payload, 0, 0 };
        if (McpHubClose(hub) == 1) return;
        McpHubTake(hub, &result, &b);
        Delay(1);
    }
    CHECK(0 && "close quiesced");
}

static APTR new_group(void)
{
    struct TagItem tags[] = {
        { MCPH_Wake, wake }, { MCPH_ResultBudget, 16384 }, { TAG_DONE, 0 }
    };
    return McpHubCreate(tags);
}

static void queued_deadline(void)
{
    struct TagItem tags[] = {
        { MCPH_Wake, wake }, { MCPH_ResultBudget, 24576 }, { TAG_DONE, 0 }
    };
    APTR hub = McpHubCreate(tags);
    struct McpHubResult result;
    LONG first, second, short_peer, a, b, c;
    CHECK(hub && await(hub, 0, 1));
    if (!hub) return;
    first = add(hub, "one-stall", 8767, NULL, 1);
    second = add(hub, "two-stall", 8765, NULL, 1);
    short_peer = add_with_timeout(hub, "short", 8765, NULL, 1, 750);
    CHECK(first > 0 && second > 0 && short_peer > 0);
    if (first > 0 && second > 0 && short_peer > 0 &&
        await(hub, first, MCP_HUB_S_READY) && await(hub, second, MCP_HUB_S_READY) &&
        await(hub, short_peer, MCP_HUB_S_READY)) {
        a = McpHubSubmit(hub, first, "test_sleep", "{\"ms\":4000}", NULL);
        b = McpHubSubmit(hub, second, "test_sleep", "{\"ms\":4000}", NULL);
        Delay(12);
        c = McpHubSubmit(hub, short_peer, "list_volumes", "{}", NULL);
        CHECK(a > 0 && b > 0 && c > 0);
        if (take(hub, &result, sizeof payload - 1) == 1) {
            printf("queued deadline: expected %ld, received %lu, outcome %ld, effect %ld\n",
                   (long)c, (unsigned long)result.operation, (long)result.outcome, (long)result.effect);
            CHECK(result.operation == (ULONG)c && result.outcome == MCPR_TIMEOUT && result.effect == MCPF_NONE);
        } else CHECK(0 && "queued deadline result");
        CHECK(McpHubCancel(hub, a) == 1 && McpHubCancel(hub, b) == 1);
    } else CHECK(0 && "queued deadline peers were ready");
    drain_close(hub);
}

static int loaded(void)
{
    int found;
    Forbid();
    found = FindName(&SysBase->LibList, "mcp.library") != NULL;
    Permit();
    return found;
}

int main(void)
{
    struct McpHubInfo info = {0};
    struct McpHubResult result = {0};
    struct McpHubBuffer catalog = { NULL, 0, 0, 0 };
    struct TagItem endpoint[] = { { MCPA_Small, 1 }, { MCPA_Port, 8768 }, { TAG_DONE, 0 } };
    LONG a, slow, wrong, late, small, one, two, why, replacement, old_generation;
    ULONG installed, before, group_start;
    APTR hub, server = NULL;
    BYTE bit;
    int i;
    McpLibBase = OpenLibrary("mcp.library", 0);
    if (!McpLibBase || McpQuery(McpLibBase, MCPQ_REVISION) < 8) return 20;
    installed = FindTask(NULL)->tc_SigAlloc;
    if ((bit = AllocSignal(-1)) < 0) return 20;
    wake = 1UL << bit;
    group_start = before = AvailMem(MEMF_ANY);
    hub = new_group();
    CHECK(hub && await(hub, 0, 1));
    if (!hub) return 20;
    CHECK(McpHubInfo(hub, 0, &info) == 1 && info.workers == 2);
    printf("empty hub: engine %lu, stacks %lu, AvailMem delta %ld\n",
           (unsigned long)info.engine_bytes, (unsigned long)info.stack_bytes, (long)(before - AvailMem(MEMF_ANY)));
    CHECK(McpQuery(McpLibBase, MCPQ_MANAGED) == 1 && (McpQuery(McpLibBase, MCPQ_WHY) & MCPW_MANAGED));
    CHECK(add(hub, "two-lanes", 8765, NULL, 2) < 0);
    a = add(hub, "healthy", 8765, NULL, 1);
    slow = add(hub, "slow", 8767, NULL, 1);
    wrong = add(hub, "wrong", 8769, "wrong-lab-token-123", 1);
    late = add(hub, "late", 8768, NULL, 1);
    CHECK(a > 0 && slow > 0 && wrong > 0 && late > 0);
    if (a < 0 || slow < 0 || wrong < 0 || late < 0) goto out;
    Delay(25);                     /* the library lists peers even while the owner is asleep */
    CHECK(await(hub, (ULONG)a, MCP_HUB_S_READY));
    CHECK(await(hub, (ULONG)slow, MCP_HUB_S_READY));
    CHECK(await(hub, (ULONG)wrong, MCP_HUB_S_STOPPED));
    CHECK(state(hub, (ULONG)wrong, &info) == MCP_HUB_S_STOPPED && strstr(info.peer.why, "401"));
    CHECK(await(hub, (ULONG)late, MCP_HUB_S_BACKOFF));
    CHECK(McpHubCatalog(hub, a, &catalog) == -1 && catalog.length && catalog.generation == 1);
    catalog.data = payload;
    catalog.capacity = sizeof payload - 1;
    CHECK(McpHubCatalog(hub, a, &catalog) == 1 && catalog.generation == 1);
    payload[catalog.length] = 0;
    CHECK(strstr(payload, "\"list_volumes\""));
    before = AvailMem(MEMF_ANY);
    printf("configured group: AvailMem delta %ld\n", (long)(group_start - before));

    one = McpHubSubmit(hub, slow, "test_sleep", "{\"ms\":4000}", &why);
    two = McpHubSubmit(hub, a, "list_volumes", "{}", &why);
    CHECK(one > 0 && two > 0 && one != two);
    small = McpHubSubmit(hub, a, "list_volumes", "{}", &why);
    CHECK(small < 0 && why == MCP_HUB_Q_FULL);
    CHECK(take(hub, &result, 0) == -1 && result.operation == (ULONG)two && result.length);
    CHECK(McpHubInfo(hub, 0, &info) == 1 && info.held_result_bytes == 16384);
    CHECK(take(hub, &result, sizeof payload - 1) == 1 && result.operation == (ULONG)two &&
          result.peer == (ULONG)a && result.outcome == MCPR_OK && result.effect == MCPF_DONE &&
          strstr(payload, "volumes"));
    CHECK(McpHubCancel(hub, two) == 0);
    CHECK(McpHubCancel(hub, one) == 1 && McpHubCancel(hub, one) == 0);
    CHECK(take(hub, &result, sizeof payload - 1) == 1 && result.operation == (ULONG)one &&
          result.outcome == MCPR_CANCELLED);
    printf("call/release AvailMem delta %ld\n", (long)(before - AvailMem(MEMF_ANY)));

    old_generation = (LONG)catalog.generation;
    CHECK(McpHubPeer(hub, a, MCPH_Refresh));
    CHECK(await(hub, (ULONG)a, MCP_HUB_S_READY));
    CHECK(McpHubCatalog(hub, a, &catalog) == 1 && catalog.generation > (ULONG)old_generation);

    server = McpEpCreate(endpoint);
    CHECK(server && !McpEpStart(server));
    CHECK(await(hub, (ULONG)late, MCP_HUB_S_READY));
    CHECK(McpHubPeer(hub, late, MCPH_Disable) && await(hub, (ULONG)late, MCP_HUB_S_STOPPED));
    CHECK(McpHubPeer(hub, late, MCPH_Enable) && await(hub, (ULONG)late, MCP_HUB_S_READY));
    CHECK(McpHubPeer(hub, wrong, MCPH_Remove) && await(hub, (ULONG)wrong, -1));
    replacement = add(hub, "replacement", 8765, NULL, 1);
    CHECK(replacement > 0 && replacement != wrong && !McpHubPeer(hub, wrong, MCPH_Disable));
    CHECK(await(hub, (ULONG)replacement, MCP_HUB_S_READY));
    CHECK(McpHubInfo(hub, 0, &info) == 1 && info.workers == 2 && info.held_result_bytes == 0);
    printf("four peers: engine %lu, stacks %lu\n", (unsigned long)info.engine_bytes, (unsigned long)info.stack_bytes);

#ifdef MCP_TEST_HUB_STACK
    printf("sampled stack worker %lu coordinator %lu\n",
           (unsigned long)info.sampled_worker, (unsigned long)info.sampled_coordinator);
    CHECK(info.sampled_worker && info.sampled_worker < MCP_HUB_WORKER_STACK && info.sampled_coordinator);
#endif
    one = McpHubSubmit(hub, slow, "test_sleep", "{\"ms\":4000}", &why);
    CHECK(one > 0 && !McpHubClose(hub));
    CHECK(McpHubSubmit(hub, a, "list_volumes", "{}", &why) < 0);
    CHECK(take(hub, &result, sizeof payload - 1) == 1 &&
          result.operation == (ULONG)one && result.outcome == MCPR_CANCELLED);
out:
    if (server) {
        McpEpStop(server);
        CHECK(McpEpDispose(server));
    }
    drain_close(hub);
    queued_deadline();
    for (i = 0; i < 5; i++) {
        hub = new_group();
        if (!hub) { CHECK(hub != NULL); break; }
        drain_close(hub);
    }
    Delay(5);
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 20; i++) {
        hub = new_group();
        if (!hub) { CHECK(hub != NULL); break; }
        drain_close(hub);
    }
    CHECK(i == 20);
    Delay(5);
    printf("twenty idle groups: AvailMem delta %ld\n", (long)(before - AvailMem(MEMF_ANY)));
    CHECK(McpQuery(McpLibBase, MCPQ_MANAGED) == 0 && !(McpQuery(McpLibBase, MCPQ_WHY) & MCPW_MANAGED));
    FreeSignal(bit);
    CHECK(FindTask(NULL)->tc_SigAlloc == installed);
    RemLibrary(McpLibBase);
    CloseLibrary(McpLibBase);
    CHECK(!loaded());
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
