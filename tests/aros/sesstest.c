/* L3 of ISSUE-0012: provider sessions through mcp.library. Ownership, isolation between
 * endpoints, validation of handles, the wake-up by signal, a session that outlives its loop,
 * and memory. A provider here is a process of this program that answers with a word (model
 * C); the trial of ADR 011 covers C, D and A with the real providers. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include "../../src/net/mcp_call.h"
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

/* ---- a provider: one tool, answers with its word ---- */
typedef struct {
    mcp_session *s;
    uint64_t gen;
    const char *word;
    volatile int stop, ended, served, woken;
    struct Task *volatile task;
} prov;
static mcp_node tn[2][8];
static mcp_tool tools[2][1] = {
    { { "same", NULL, "Says its word", "{\"type\":\"object\"}", tn[0], 8, 1, 1, NULL, NULL, { 0, 0, 0 } } },
    { { "same", NULL, "Says its word", "{\"type\":\"object\"}", tn[1], 8, 1, 1, NULL, NULL, { 0, 0, 0 } } },
};

static void prov_run(void)
{
    prov *p = FindTask(NULL)->tc_UserData;
    BYTE sig = AllocSignal(-1);
    mcp_pcall *c;
    ULONG got;
    p->task = FindTask(NULL);
    McpProvSetWake(p->s, &p->gen, FindTask(NULL), 1UL << sig);
    for (;;) {
        while ((c = McpProvTake(p->s, &p->gen)) != NULL) {
            mcp_writer w;
            uint64_t serial = c->serial;
            mcp_w_init(&w, c->buf, c->cap);
            mcp_w_cstr(&w, p->word);
            McpProvAnswer(c, &serial, (ULONG)w.len, 0);
            p->served++;
        }
        if (p->stop && McpProvClose(p->s, &p->gen)) break;
        got = Wait(1UL << sig | SIGBREAKF_CTRL_F);
        if (got & 1UL << sig) p->woken++;
    }
    Forbid();                       /* gone before anyone may unload this code */
    FreeSignal(sig);
    p->task = NULL;
    p->ended = 1;
}

static int prov_start(prov *p, mcp_session *s, const char *word)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)prov_run }, { NP_Name, (IPTR)"sesstest provider" }, { NP_UserData, (IPTR)p },
                           { NP_StackSize, 16384 }, { TAG_DONE, 0 } };
    memset(p, 0, sizeof *p);
    p->s = s;
    p->word = word;
    if (!McpEpSessionGen(s, &p->gen)) return 0;
    return CreateNewProc(t) != NULL;
}

static void prov_end(prov *p)
{
    int i;
    p->stop = 1;
    for (i = 0; i < 200 && !p->ended; i++) {
        Forbid();
        if (p->task) Signal(p->task, SIGBREAKF_CTRL_F);
        Permit();
        Delay(1);
    }
}

/* ---- the endpoints and a client ---- */
static APTR make(int port, int sessions, ULONG ledger)
{
    const char *why = NULL;
    struct TagItem t[] = { { MCPA_Small, TRUE }, { MCPA_Port, (IPTR)port }, { MCPA_RunMs, 2000 }, { MCPA_MaxTools, 1 },
                           { MCPA_SchemaNodes, 8 }, { MCPA_Sessions, (IPTR)sessions }, { MCPA_SessionCalls, 2 },
                           { MCPA_CallBytes, 512 }, { ledger ? MCPA_LedgerTotal : TAG_IGNORE, ledger },
                           { MCPA_Error, (IPTR)&why }, { TAG_DONE, 0 } };
    APTR ep = McpEpCreate(t);
    if (!ep) printf("info create: %s\n", why ? why : "?");
    return ep;
}

static mcp_session *open_session(APTR ep, int which, int slot, const char **why)
{
    struct TagItem t[] = { { MCPS_Name, (IPTR)"word" }, { MCPS_Tools, (IPTR)tools[which] }, { MCPS_ToolCount, 1 },
                           { slot >= 0 ? MCPS_Slot : TAG_IGNORE, (IPTR)slot }, { MCPS_Error, (IPTR)why }, { TAG_DONE, 0 } };
    *why = NULL;
    return McpEpSessionOpen(ep, t);
}

static plat net;
static int call(int port, const char *word)
{
    static char req[2048], buf[8192];
    static mcp_node nodes[256];
    char host[32];
    mcp_peer peer = { "sesstest", "0", host, "/mcp" , 0, NULL, NULL, NULL };
    mcp_rx rx;
    mcp_doc d;
    int node;
    size_t n;
    sprintf(host, "127.0.0.1:%d", port);
    n = mcp_client_request(&peer, 2, "tools/call", "same", NULL, NULL, -1, req, sizeof req);
    mcp_rx_init(&rx, 2, buf, sizeof buf, nodes, 256);
    if (!n || mcp_call(&net, 0x7F000001u, (uint16_t)port, req, n, &rx, 5000) != MCP_CALL_OK) return 0;
    if (mcp_rx_answer(&rx, &d, &node) != MCP_C_RESULT) return 0;
    return strstr(buf, word) != NULL;
}

int main(void)
{
    APTR e1, e2, e3;
    mcp_session *s1, *s2, *sx;
    prov p1, p2;
    const char *why;
    uint64_t g = 0;
    long rounds[4];
    int r, i, bad;

    if (!plat_init(&net)) { printf("no network\n"); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    CHECK(McpQuery(McpLibBase, MCPQ_REVISION) >= 3, "revision 3 or later");

    e1 = make(8781, 2, 0);
    e2 = make(8782, 1, 0);
    e3 = make(8783, 0, 0);
    CHECK(e1 && e2 && e3, "three endpoints, two with sessions");
    if (!e1 || !e2 || !e3) return 20;
    CHECK(McpEpQuery(e3, MCPE_BLOCK) < McpEpQuery(e1, MCPE_BLOCK), "an endpoint without sessions pays for none (%lu < %lu bytes)",
          (unsigned long)McpEpQuery(e3, MCPE_BLOCK), (unsigned long)McpEpQuery(e1, MCPE_BLOCK));
    CHECK(!open_session(e1, 0, -1, &why) && why, "no session before the endpoint runs (%s)", why ? why : "");
    CHECK(!McpEpStart(e1) && !McpEpStart(e2) && !McpEpStart(e3), "started");
    CHECK(!open_session(e3, 0, -1, &why) && why, "none on an endpoint without sessions (%s)", why ? why : "");

    s1 = open_session(e1, 0, -1, &why);
    s2 = open_session(e2, 1, -1, &why);
    CHECK(s1 && s2, "the same tool name opened in two endpoints: names are each endpoint's");
    CHECK(!open_session(e1, 1, 1, &why) && why, "the same name twice in one endpoint refused (%s)", why ? why : "");
    CHECK(McpEpSessionQuery(s1, MCPX_STATE) == 1 && McpEpSessionQuery(s1, MCPX_SLOT) == 0, "open, in slot 0");
    CHECK(prov_start(&p1, s1, "one") && prov_start(&p2, s2, "two"), "two providers started");
    Delay(10);
    CHECK(call(8781, "one") && call(8782, "two"), "each endpoint answered by its own provider");
    CHECK(p1.woken >= 1 && p2.woken >= 1, "woken by signal, not called (%d, %d)", p1.woken, p2.woken);
    CHECK(McpEpQuery(e1, MCPE_DONE) == 1 && McpEpQuery(e2, MCPE_DONE) == 1, "one call each counted by its endpoint");

    /* Handles: anything that is not a session is refused, not followed. */
    {
        static mcp_session fake;
        CHECK(McpProvTake(&fake, &g) == NULL && McpProvClose(&fake, &g) == 1 && McpEpSessionQuery(&fake, MCPX_STATE) == (IPTR)-1,
              "a pointer that is not a session: refused");
    }
    CHECK(!McpProvClose(s1, &g) || g != p1.gen, "an old generation closes nothing");
    CHECK(call(8781, "one"), "still answering after a call with a wrong generation");

    CHECK(McpEpStop(e1) == 0 && McpEpDispose(e1) == 0, "stopped with a session open: dispose refused");
    prov_end(&p1);
    CHECK(p1.ended, "the provider closed after its loop had ended, and nothing broke");
    CHECK(McpEpSessionQuery(s1, MCPX_PINNED) == 0, "no longer pinned");
    CHECK(McpEpDispose(e1) == 1, "then disposed");
    CHECK(call(8782, "two"), "the other endpoint unaffected");

    /* Ledger: an endpoint with room for one block has no room for two; the other's is its own. */
    e1 = make(8781, 2, 1024);
    CHECK(e1 && !McpEpStart(e1), "an endpoint with room for one block");
    s1 = open_session(e1, 0, 0, &why);
    sx = open_session(e1, 1, 1, &why);      /* tools[1] is "same" too, but s1 is open: name taken */
    CHECK(s1 && !sx, "second session refused (%s)", why ? why : "");
    tools[1][0].name = "other";
    sx = open_session(e1, 1, 1, &why);
    CHECK(!sx && why, "with another name, refused for want of room (%s)", why ? why : "");
    tools[1][0].name = "same";
    CHECK(McpEpSessionQuery(s2, MCPX_STATE) == 1 && call(8782, "two"), "the other endpoint's session untouched");
    McpEpSessionGone(s1, 1);
    CHECK(McpEpSessionQuery(s1, MCPX_PINNED) == 0, "a session declared gone and ended: free");
    CHECK(McpEpStop(e1) == 0 && McpEpDispose(e1) == 1, "stopped and disposed");

    /* Memory: rounds of create, open, call, provider end, dispose. */
    bad = 0;
    for (r = 0; r < 4; r++) {
        long before;
        Delay(20);
        before = (long)AvailMem(MEMF_ANY);
        for (i = 0; i < 5; i++) {
            APTR e = make(8781, 1, 0);
            mcp_session *s = e && !McpEpStart(e) ? open_session(e, 0, -1, &why) : NULL;
            if (!s || !prov_start(&p1, s, "one")) { bad++; continue; }
            Delay(5);
            if (!call(8781, "one")) bad++;
            McpEpStop(e);
            prov_end(&p1);
            if (!McpEpDispose(e)) bad++;
        }
        Delay(20);
        rounds[r] = (long)AvailMem(MEMF_ANY) - before;
    }
    CHECK(bad == 0, "20 rounds of endpoint, session, provider, call, end");
    printf("info memory per round of 5: %ld %ld %ld %ld\n", rounds[0], rounds[1], rounds[2], rounds[3]);
    CHECK(rounds[2] > -40 && rounds[2] < 40 && rounds[3] > -40 && rounds[3] < 40, "less than 8 bytes a cycle after two warm-up rounds");

    McpEpStop(e2);
    prov_end(&p2);
    CHECK(McpEpDispose(e2) == 1 && McpEpStop(e3) == 0 && McpEpDispose(e3) == 1, "the rest disposed");
    CHECK(McpQuery(McpLibBase, MCPQ_HOLDS) == 0, "no holds left");
    CloseLibrary(McpLibBase);
    plat_done(&net);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
