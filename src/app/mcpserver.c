/* mcpserver - read-only MCP server for AROS (M1 prototype, plain HTTP).
 * Loopback unless LISTEN is given; off loopback, TLS or the lab's LABPLAIN (mcp_secopt). No tool is exposed unless named. test_* tools (slow, for the
 * cancellation benches) exist only with TEST, never in a production catalog.
 * Built with MCP_VIA_LIB, the same tools go through mcp.library (ISSUE-0012 L2): the
 * program links nothing of the core and owns no socket. */
#include "mcp_build.h"
#ifdef MCP_VIA_LIB
#include "../lib/mcplib_priv.h"
#else
#include "../net/mcp_loop.h"
#include "mcp_publish.h"
#endif
#include "mcp_secopt.h"
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = MCP_VER("mcpserver 0.1 (30.11.2026)");

/* Names only, from the dos list in memory: no device is touched. */
static int list_volumes(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    struct DosList *dl;
    (void)u; (void)tok; (void)a; (void)n; (void)err;
    mcp_w_obj(w);
    mcp_w_key(w, "volumes");
    mcp_w_arr(w);
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) != NULL) {
        const char *s = AROS_BSTR_ADDR(dl->dol_Name);
        mcp_w_obj(w);
        mcp_w_key(w, "name");
        mcp_w_latin1(w, s, AROS_BSTR_strlen(dl->dol_Name));
        mcp_w_key(w, "mounted");
        mcp_w_bool(w, dl->dol_Task != NULL);
        mcp_w_obj_end(w);
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    mcp_w_arr_end(w);
    mcp_w_obj_end(w);
    return 0;
}

/* Cancellation probe; only for tests, never exposed unless asked for. Runs are counted and printed
 * at stop: benches see what reached the server, whatever a client says. */
static unsigned long sleeps;            /* under Forbid: workers run tools concurrently */
static int test_sleep(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int64_t ms = 0;
    (void)u;
    Forbid();
    sleeps++;
    Permit();
    mcp_json_int(a, mcp_json_get(a, n, "ms"), &ms);
    for (; ms > 0; ms -= 20) {
        if (tok->cancelled(tok->ctx)) { *err = "cancelled"; return 1; }
        Delay(1);
    }
    mcp_w_cstr(w, "slept");
    return 0;
}

/* Test tools (test_*: slow, for cancellation benches) exist only with TEST: never in a production
 * catalog. EXPOSE naming one without TEST is an error, not a silent omission. */
static int test_tool(const char *name) { return !strncmp(name, "test_", 5); }
static const char *check_expose(char **e, int test)
{
    for (; e && *e; e++)
        if (test_tool(*e) && !test) return "test tools need TEST";
    return NULL;
}


#ifdef MCP_VIA_LIB
struct Library *McpLibBase;
static const struct { const char *name, *title, *description, *schema; mcp_tool_fn fn; } tools[] = {
    { "list_volumes", "List volumes", "Lists the DOS volumes known to this AROS system.",
      "{\"type\":\"object\",\"additionalProperties\":false}", list_volumes },
    { "test_sleep", NULL, "Waits; for testing cancellation.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
      test_sleep },
};

/* TLS through mcp.library, which opens mcptls.library only for an endpoint that asks (T3). The
 * security options (where it listens, TLS, the token, publication) are mcp_secopt's, shared with
 * ardamcp. */
#define TEMPLATE "EXPOSE/M,RUNMS/K/N,SMALL/S,NOLEGACY/S,TEST/S," MCP_SECOPT_TEMPLATE
enum { A_EXPOSE, A_RUNMS, A_SMALL, A_NOLEGACY, A_TEST, A_SEC, A_COUNT = A_SEC + SO_COUNT };

int main(void)
{
    IPTR args[A_COUNT] = { 0 };
    struct RDArgs *rd = ReadArgs(TEMPLATE, args, NULL);
    struct mcp_secopt so;
    const char *err = NULL;
    APTR ep = NULL;
    unsigned long before, i;
    int rc = 20;
    LONG r;

    if (!rd) { PrintFault(IoErr(), "mcpserver"); return 20; }
    err = mcp_secopt_read(&so, &args[A_SEC], 8765);
    before = AvailMem(MEMF_ANY);
    if (!err && !(McpLibBase = OpenLibrary("mcp.library", 0))) err = "no mcp.library";
    if (!err) {
        struct TagItem sec[MCP_SECOPT_TAGS];
        struct TagItem t[] = {
            { MCPA_Small, args[A_SMALL] ? TRUE : FALSE },
            { MCPA_RunMs, args[A_RUNMS] ? (IPTR)*(LONG *)args[A_RUNMS] : 30000 },
            { MCPA_Name, (IPTR)"aros-mcp" },
            { MCPA_Version, (IPTR)"0.1" },
            { MCPA_Instructions, (IPTR)"Read-only information about an AROS system." },
            { MCPA_MaxTools, 4 },
            { MCPA_SchemaNodes, 64 },
            { MCPA_Legacy, args[A_NOLEGACY] ? FALSE : TRUE },
            { MCPA_Error, (IPTR)&err },
            { TAG_MORE, (IPTR)sec }
        };
        mcp_secopt_tags(&so, sec);
        ep = McpEpCreate(t);
    }
    mcp_secopt_done(&so);                           /* PEMs and token copied into the endpoint's block */
    if (!err) err = check_expose((char **)args[A_EXPOSE], args[A_TEST] != 0);
    for (i = 0; ep && !err && i < sizeof tools / sizeof *tools; i++) {
        char **e;
        int exposed = 0;
        if (test_tool(tools[i].name) && !args[A_TEST]) continue;
        for (e = (char **)args[A_EXPOSE]; e && *e; e++)
            if (!strcmp(*e, tools[i].name)) exposed = 1;
        {
            struct TagItem t[] = {
                { MCPT_Name, (IPTR)tools[i].name },
                { tools[i].title ? MCPT_Title : TAG_IGNORE, (IPTR)tools[i].title },
                { MCPT_Description, (IPTR)tools[i].description },
                { MCPT_Schema, (IPTR)tools[i].schema },
                { MCPT_Exposed, exposed },
                { MCPT_Function, (IPTR)tools[i].fn },
                { MCPT_SchemaNodes, 32 },
                { TAG_DONE, 0 }
            };
            err = (const char *)McpEpAddTool(ep, t);
        }
    }
    if (ep && !err && !(err = (const char *)McpEpStart(ep))) {
        Wait(SIGBREAKF_CTRL_C);
        r = McpEpStop(ep);
        rc = (int)r;
        printf("stopped rc %d: accepted %lu done %lu cancelled %lu timeout %lu refused %lu\n", rc,
               (unsigned long)McpEpQuery(ep, MCPE_ACCEPTED), (unsigned long)McpEpQuery(ep, MCPE_DONE),
               (unsigned long)McpEpQuery(ep, MCPE_CANCELLED), (unsigned long)McpEpQuery(ep, MCPE_TIMEOUT),
               (unsigned long)McpEpQuery(ep, MCPE_REFUSED));
        if (args[A_TEST]) printf("test_sleep runs %lu\n", sleeps);
        printf("eras: modern %lu legacy %lu version-refused %lu\n", (unsigned long)McpEpQuery(ep, MCPE_MODERN),
               (unsigned long)McpEpQuery(ep, MCPE_LEGACY), (unsigned long)McpEpQuery(ep, MCPE_VERSION_REFUSED));
        printf("endpoint block %lu bytes\n", (unsigned long)McpEpQuery(ep, MCPE_BLOCK));
        if (args[A_SEC + SO_TOKENFILE]) printf("auth: bearer, refused %lu\n", (unsigned long)McpEpQuery(ep, MCPE_AUTH_REFUSED));
        if (McpEpQuery(ep, MCPE_TLS))
            printf("tls: handshakes %lu, failed %lu, refused at the limit %lu; arena reserved %lu, peak %lu\n",
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_HANDSHAKES), (unsigned long)McpEpQuery(ep, MCPE_TLS_FAILED),
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_REFUSED), (unsigned long)McpEpQuery(ep, MCPE_TLS_RESERVED),
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_PEAK));
        if (args[A_SEC + SO_PUBLISH]) printf("dnssd: registrations %lu, lost %lu, announced names refused as Host %lu, own follows begun %lu, still open %lu\n",
                                    (unsigned long)McpEpQuery(ep, MCPE_REGISTRATIONS), (unsigned long)McpEpQuery(ep, MCPE_PUBLISH_LOST),
                                    (unsigned long)McpEpQuery(ep, MCPE_HOST_REFUSED), (unsigned long)McpEpQuery(ep, MCPE_FOLLOWS),
                                    (unsigned long)McpEpQuery(ep, MCPE_FOLLOWS_OPEN));
    } else if (!err && !ep) err = "cannot create the endpoint";
    if (ep && !McpEpDispose(ep)) printf("mcpserver: endpoint not disposed\n");
    if (McpLibBase) CloseLibrary(McpLibBase);
    if (!err) printf("memory before %lu after %lu\n", before, (unsigned long)AvailMem(MEMF_ANY));
    if (err) printf("mcpserver: %s\n", err);
    FreeArgs(rd);
    return err || rc ? 20 : 0;
}
#else
static mcp_node sn[2][32];
static mcp_tool tools[] = {
    { "list_volumes", "List volumes", "Lists the DOS volumes known to this AROS system.",
      "{\"type\":\"object\",\"additionalProperties\":false}", sn[0], 32, 1, 0, list_volumes, NULL, { 0, 0, 0 } },
    { "test_sleep", NULL, "Waits; for testing cancellation.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
      sn[1], 32, 1, 0, test_sleep, NULL, { 0, 0, 0 } },
};
static mcp_tool *table[4];
static mcp_server server = { "aros-mcp", "0.1", "Read-only information about an AROS system.", table, 4, 0, NULL, 0, NULL, 0 };

#ifdef MCP_TLS
#include "../net/mcp_tls.h"
#endif
#define TEMPLATE "EXPOSE/M,RUNMS/K/N,SMALL/S,NOLEGACY/S,TEST/S," MCP_SECOPT_TEMPLATE
enum { A_EXPOSE, A_RUNMS, A_SMALL, A_NOLEGACY, A_TEST, A_SEC, A_COUNT = A_SEC + SO_COUNT };
#define SA(x) args[A_SEC + SO_##x]

static plat net;
static void ready(void *v) { if (v) mcp_publish_start(v, &net); }

int main(void)
{
    IPTR args[A_COUNT] = { 0 };
    struct RDArgs *rd = ReadArgs(TEMPLATE, args, NULL);
    const mcp_profile *prof;
    void *mem = NULL;
    mcp_loop *loop = NULL;
    mcp_loop_config cfg;
    const char *err = NULL, *hosts[10] = { 0 };    /* 3 fixed, 5 for what the publication learns */
    struct mcp_secopt so;
    char h[3][64];
    mcp_publish pub;
    unsigned long before, i;
    int rc = 20, port;

    if (!rd) { PrintFault(IoErr(), "mcpserver"); return 20; }
    err = mcp_secopt_read(&so, &args[A_SEC], 8765);
    port = (int)so.port;
#ifndef MCP_TLS
    if (!err && SA(TLSCERT)) err = "TLSCERT: this build has no TLS";
#endif
    server.no_legacy = args[A_NOLEGACY] != 0;
    if (!err) err = check_expose((char **)args[A_EXPOSE], args[A_TEST] != 0);
    for (i = 0; i < sizeof tools / sizeof *tools; i++) {
        char **e;
        if (test_tool(tools[i].name) && !args[A_TEST]) continue;
        for (e = (char **)args[A_EXPOSE]; e && *e; e++)
            if (!strcmp(*e, tools[i].name)) tools[i].exposed = 1;
        if (!err) err = mcp_server_add_tool(&server, &tools[i]);
    }
    before = AvailMem(MEMF_ANY);
    prof = args[A_SMALL] ? &mcp_profile_small : &mcp_profile_default;
    if (!err && !(mem = AllocVec(mcp_loop_size(prof), MEMF_ANY))) err = "no memory";
    if (!err && !plat_init(&net)) err = "no bsdsocket.library or signals";
    if (!err) {
        snprintf(h[0], sizeof h[0], "127.0.0.1:%d", port);
        snprintf(h[1], sizeof h[1], "localhost:%d", port);
        hosts[0] = h[0];
        hosts[1] = h[1];
        if (SA(HOST)) {
            snprintf(h[2], sizeof h[2], "%.50s:%d", (char *)SA(HOST), port);
            hosts[2] = h[2];
        }
        memset(&cfg, 0, sizeof cfg);
        cfg.ip = (uint32_t)so.addr;
        cfg.port = (uint16_t)port;
        cfg.http.path = "/mcp";
        cfg.http.hosts = hosts;
        cfg.read_ms = cfg.write_ms = 10000;
        cfg.run_ms = args[A_RUNMS] ? *(LONG *)args[A_RUNMS] : 30000;
        cfg.rate = 50;
        cfg.burst = 100;
        if (so.token[0]) cfg.http.bearer = so.token; /* the loop checks it, and refuses plaintext */
        cfg.auth_plain = SA(PLAINAUTH) != 0;
        memset(&pub, 0, sizeof pub);
        pub.name = (const char *)SA(PUBLISH);
        pub.port = port;
        pub.hosts = &hosts[SA(HOST) ? 3 : 2];      /* from the first free slot: the list ends at a NULL */
        pub.slots = 5;
        pub.plain = SA(PLAIN) != 0;
#ifdef MCP_TLS
        mcp_tls *tls = NULL;
        void *tmem = NULL;
        if (so.crt) {
            size_t n = mcp_tls_size(prof->conns, 0);
            if (!(tmem = AllocVec(n, MEMF_ANY))) err = "no memory for TLS";
            else if (!(err = mcp_tls_init(tmem, n, prof->conns, 0, so.crt, so.key, &tls))) cfg.tls = mcp_tls_transport(tls);
            cfg.handshake_ms = SA(HANDSHAKEMS) ? *(LONG *)SA(HANDSHAKEMS) : 10000;
        }
        pub.tls = tls != NULL;
        if (!err)
#endif
        err = mcp_loop_init(mem, mcp_loop_size(prof), prof, &cfg, &server, &loop);
        if (!err) rc = mcp_loop_run(loop, &net, ready, SA(PUBLISH) ? &pub : NULL);
#ifdef MCP_TLS
        if (tls) {
            if (!err) printf("tls: handshakes %lu (TLS 1.3 %lu, 1.2 %lu), failed %lu, refused at the limit %lu; last %s %s;"
                             " pool reserved %lu, peak %lu, in use at the end %lu\n",
                             loop->n_handshakes, loop->n_tls13, loop->n_tls12, loop->n_handshake_failed, loop->n_handshake_refused,
                             loop->tls_version ? loop->tls_version : "-", loop->tls_suite ? loop->tls_suite : "-",
                             (unsigned long)mcp_tls_size(prof->conns, 0), (unsigned long)mcp_tls_peak(tls), (unsigned long)mcp_tls_in_use(tls));
            mcp_tls_free(tls);
        }
        if (tmem) FreeVec(tmem);
#endif
        mcp_publish_stop(&pub);
        plat_done(&net);
        if (err) rc = 20;
        else if (rc == -1) err = "cannot listen or start workers";
        else {
            printf("stopped rc %d: accepted %lu done %lu cancelled %lu timeout %lu refused %lu\n", rc,
                   loop->n_accepted, loop->n_done, loop->n_cancelled, loop->n_timeout, loop->n_refused);
            if (args[A_TEST]) printf("test_sleep runs %lu\n", sleeps);
            printf("eras: modern %lu legacy %lu version-refused %lu\n", loop->n_modern, loop->n_legacy, loop->n_version);
            if (SA(TOKENFILE)) printf("auth: bearer, refused %lu\n", loop->n_auth_refused);
        }
    }
    mcp_secopt_done(&so);
    if (mem) FreeVec(mem);
    if (!err) printf("memory before %lu after %lu\n", before, (unsigned long)AvailMem(MEMF_ANY));
    if (err) printf("mcpserver: %s\n", err);
    FreeArgs(rd);
    return rc ? 20 : 0;
}
#endif
