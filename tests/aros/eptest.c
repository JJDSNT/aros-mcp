/* L2 of ISSUE-0012: an endpoint through mcp.library, in process.
 *   eptest            the checks (needs "eptest serve 8771" running in another program)
 *   eptest serve PORT an endpoint of another program until CTRL-C
 * The test's own calls use the linked client; the server side is all the library's. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include "../../src/net/mcp_call.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *McpLibBase;
#define ROUNDS 8
static int fails;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, u ? (const char *)u : "hello");
    return 0;
}

static APTR make(int port, const char *word)
{
    const char *why = NULL;
    struct TagItem ct[] = { { MCPA_Small, TRUE }, { MCPA_Port, port }, { MCPA_RunMs, 2000 },
                            { MCPA_MaxTools, 1 }, { MCPA_SchemaNodes, 8 }, { MCPA_Error, (IPTR)&why }, { TAG_DONE, 0 } };
    struct TagItem tt[] = { { MCPT_Name, (IPTR)"hello" }, { MCPT_Description, (IPTR)"Says a word" },
                            { MCPT_Exposed, TRUE }, { MCPT_Function, (IPTR)hello }, { MCPT_UserData, (IPTR)word },
                            { MCPT_SchemaNodes, 8 }, { TAG_DONE, 0 } };
    APTR ep = McpEpCreate(ct);
    if (!ep) { printf("info create: %s\n", why ? why : "?"); return NULL; }
    if ((why = (const char *)McpEpAddTool(ep, tt)) != NULL) { printf("info add tool: %s\n", why); McpEpDispose(ep); return NULL; }
    return ep;
}

static plat net;
/* tools/call hello on port: 1 if the answer holds word. */
static int call(int port, const char *word)
{
    static char req[2048], buf[8192];
    static mcp_node nodes[256];
    char host[32];
    mcp_peer peer = { "eptest", "0", host, "/mcp" , 0, NULL, NULL, NULL };
    mcp_rx rx;
    mcp_doc d;
    int node;
    size_t n;
    sprintf(host, "127.0.0.1:%d", port);
    n = mcp_client_request(&peer, 2, "tools/call", "hello", NULL, NULL, -1, req, sizeof req);
    mcp_rx_init(&rx, 2, buf, sizeof buf, nodes, 256);
    if (!n || mcp_call(&net, 0x7F000001u, (uint16_t)port, req, n, &rx, 5000) != MCP_CALL_OK) return 0;
    if (mcp_rx_answer(&rx, &d, &node) != MCP_C_RESULT) return 0;
    return strstr(buf, word) != NULL;
}

static struct Library *loaded(void)
{
    struct Library *l;
    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, "mcp.library");
    Permit();
    return l;
}

static int expunge(void)
{
    struct Library *l;
    Forbid();
    if ((l = (struct Library *)FindName(&SysBase->LibList, "mcp.library")) != NULL) RemLibrary(l);
    Permit();
    return loaded() == 0;
}

static int serve(int port)
{
    APTR ep;
    const char *why;
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) return 20;
    if (!(ep = make(port, "other")) || (why = (const char *)McpEpStart(ep)) != NULL) { printf("serve: did not start\n"); return 20; }
    printf("serve: running on %d\n", port);
    Wait(SIGBREAKF_CTRL_C);
    printf("serve: stopped %ld, done %lu\n", (long)McpEpStop(ep), (unsigned long)McpEpQuery(ep, MCPE_DONE));
    McpEpDispose(ep);
    CloseLibrary(McpLibBase);
    return 0;
}

int main(int argc, char **argv)
{
    APTR ep;
    const char *why;
    struct Library *first, *keep;
    long round_bytes[ROUNDS], control[ROUNDS];
    int i, r, bad;

    if (argc > 2 && !strcmp(argv[1], "serve")) return serve(atoi(argv[2]));
    if (!plat_init(&net)) { printf("no network\n"); return 20; }
    McpLibBase = OpenLibrary("mcp.library", 0);
    CHECK(McpLibBase != 0, "opened");
    if (!McpLibBase) return 20;
    first = McpLibBase;
    CHECK(McpQuery(McpLibBase, MCPQ_HOLDS) == 1, "one hold already: the other program's endpoint");

    ep = make(8772, "hello");
    CHECK(ep != 0, "created");
    if (!ep) return 20;
    CHECK(McpQuery(McpLibBase, MCPQ_HOLDS) == 2, "two holds: two endpoints of two programs");
    CHECK(McpEpQuery(ep, MCPE_STATE) == MCPS_CREATED, "state created");
    printf("info endpoint block %lu bytes (small profile, one tool)\n", (unsigned long)McpEpQuery(ep, MCPE_BLOCK));
    CHECK(McpEpAddTool(ep, NULL) != 0, "a second tool refused: room for one was asked");
    why = (const char *)McpEpStart(ep);
    CHECK(!why, "started%s%s", why ? ": " : "", why ? why : "");
    CHECK(McpEpQuery(ep, MCPE_STATE) == MCPS_RUNNING, "running when start returned");
    CHECK(call(8772, "hello"), "called: the tool answered through the library");
    CHECK(call(8771, "other"), "the other program's endpoint answers too");
    CHECK(McpEpDispose(ep) == 0, "dispose while running: refused");
    /* One open is given back while another is kept: closing the *last* open with endpoints
     * running would let go of them (L5 orphans them; lifetest covers that). */
    keep = OpenLibrary("mcp.library", 0);
    CloseLibrary(McpLibBase);
    CHECK(!expunge() && (McpQuery(keep, MCPQ_WHY) & MCPW_ENDPOINTS), "one open given back, endpoints remain: expunge refused, and why");
    McpLibBase = OpenLibrary("mcp.library", 0);
    CHECK(McpLibBase == first && loaded() == first, "opened again: the same library, never unloaded");
    CHECK(call(8772, "hello"), "still answering");
    CHECK(McpEpStop(ep) == 0, "stopped, loop result 0");
    CHECK(McpEpQuery(ep, MCPE_STATE) == MCPS_STOPPED, "state stopped");
    CHECK(McpEpQuery(ep, MCPE_DONE) == 2 && McpEpQuery(ep, MCPE_ACCEPTED) == 2, "two accepted, two done");
    CHECK(!call(8772, "hello"), "no answer once stopped");
    CHECK(!McpEpStart(ep) && call(8772, "hello") && McpEpStop(ep) == 0, "started again, answered, stopped");
    CHECK(McpEpDispose(ep) == 1, "disposed");
    CHECK(McpQuery(McpLibBase, MCPQ_HOLDS) == 1, "one hold left: the other program's");

    /* Memory: rounds of create, start, call, stop, dispose, as looptest does for the
     * linked loop; and, as a control, rounds of the same calls to the other program's
     * endpoint only, which create and free nothing of the library's. A leak of the
     * library would show in every round; the stack's own growth shows in both. */
    bad = 0;
    for (r = 0; r < ROUNDS; r++) {
        long before;
        Delay(20);
        before = (long)AvailMem(MEMF_ANY);
        for (i = 0; i < 10; i++) {
            APTR e = make(8772, "hello");
            if (!e || McpEpStart(e) || !call(8772, "hello") || McpEpStop(e) != 0 || !McpEpDispose(e)) bad++;
        }
        Delay(20);
        round_bytes[r] = (long)AvailMem(MEMF_ANY) - before;
        before = (long)AvailMem(MEMF_ANY);
        for (i = 0; i < 10; i++) if (!call(8771, "other")) bad++;
        Delay(20);
        control[r] = (long)AvailMem(MEMF_ANY) - before;
    }
    CHECK(bad == 0, "%d rounds of 10 create, start, call, stop, dispose, and of 10 calls", ROUNDS);
    printf("info memory per round, endpoints:");
    for (r = 0; r < ROUNDS; r++) printf(" %ld", round_bytes[r]);
    printf("\ninfo memory per round, calls only:");
    for (r = 0; r < ROUNDS; r++) printf(" %ld", control[r]);
    printf("\n");
    /* A leak keeps at least one smallest allocation (8 bytes) a cycle, 80 a round, always
     * the same way; fragmentation moves both ways by less (m68k: +-72). */
    for (i = 0, r = 2; r < ROUNDS; r++) if (round_bytes[r] > -80 && round_bytes[r] < 80) i++;
    CHECK(i * 2 > ROUNDS - 2, "after two warm-up rounds, most rounds keep less than 8 bytes a cycle (%d of %d)",
          i, ROUNDS - 2);

    CloseLibrary(keep);
    CloseLibrary(McpLibBase);
    plat_done(&net);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
