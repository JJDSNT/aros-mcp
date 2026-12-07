/* mcpserver - read-only MCP server for AROS (M1 prototype, plain HTTP).
 * Loopback unless LISTEN is given; no tool is exposed unless named. test_* tools (slow, for the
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

/* ADR 015: TOKENFILE, the endpoint's Bearer token: the file's first line, its end of line and
 * trailing blanks dropped. Never printed. A file given and not readable stops the server rather
 * than running it open. 0, or -1. The endpoint checks the token itself (16 to 256 characters). */
#define TOKEN_CAP 258
static int token_file(const char *path, char out[TOKEN_CAP])
{
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    LONG n;
    if (!f) return -1;
    n = Read(f, out, TOKEN_CAP - 1);
    Close(f);
    if (n <= 0) return -1;
    out[n] = 0;
    for (n = 0; out[n] && out[n] != '\n' && out[n] != '\r'; n++) ;
    out[n] = 0;
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t')) out[--n] = 0;
    return n > 0 ? 0 : -1;
}
static void token_wipe(char *t) { volatile char *v = t; int n = TOKEN_CAP; while (n--) *v++ = 0; }

#ifdef MCP_VIA_LIB
struct Library *McpLibBase;
static const struct { const char *name, *title, *description, *schema; mcp_tool_fn fn; } tools[] = {
    { "list_volumes", "List volumes", "Lists the DOS volumes known to this AROS system.",
      "{\"type\":\"object\",\"additionalProperties\":false}", list_volumes },
    { "test_sleep", NULL, "Waits; for testing cancellation.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
      test_sleep },
};

/* TLS through mcp.library, which opens mcptls.library only for an endpoint that asks (T3). */
#define TEMPLATE "EXPOSE/M,LISTEN/K,PORT/K/N,HOST/K,RUNMS/K/N,PUBLISH/K,SMALL/S,PLAIN/S,NOLEGACY/S,TEST/S,TOKENFILE/K,PLAINAUTH/S,TLSCERT/K,TLSKEY/K,HANDSHAKEMS/K/N"
enum { A_EXPOSE, A_LISTEN, A_PORT, A_HOST, A_RUNMS, A_PUBLISH, A_SMALL, A_PLAIN, A_NOLEGACY, A_TEST, A_TOKENFILE, A_PLAINAUTH,
       A_TLSCERT, A_TLSKEY, A_HANDSHAKEMS, A_COUNT };

/* A PEM file, whole and NUL-terminated, at most 16 KB; FreeVec it. */
static char *pem(const char *path)
{
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    char *b = NULL;
    LONG n;
    if (!f) return NULL;
    if ((b = AllocVec(16385, MEMF_ANY)) && (n = Read(f, b, 16384)) > 0 && n < 16384) b[n] = 0;
    else if (b) { FreeVec(b); b = NULL; }
    Close(f);
    return b;
}

int main(void)
{
    IPTR args[A_COUNT] = { 0 };
    char *crt = NULL, *key = NULL, token[TOKEN_CAP];
    struct RDArgs *rd = ReadArgs(TEMPLATE, args, NULL);
    const char *err = NULL;
    APTR ep = NULL;
    unsigned long before, i;
    unsigned ip[4] = { 127, 0, 0, 1 };
    int rc = 20, port;
    LONG r;

    if (!rd) { PrintFault(IoErr(), "mcpserver"); return 20; }
    port = args[A_PORT] ? (int)*(LONG *)args[A_PORT] : 8765;
    if (args[A_LISTEN] &&
        (sscanf((char *)args[A_LISTEN], "%u.%u.%u.%u", &ip[0], &ip[1], &ip[2], &ip[3]) != 4 ||
         ip[0] > 255 || ip[1] > 255 || ip[2] > 255 || ip[3] > 255))
        err = "bad LISTEN address";
    if (port < 1 || port > 65535) err = "bad PORT";
    if (!err && args[A_TLSCERT]) {
        crt = pem((char *)args[A_TLSCERT]);
        key = args[A_TLSKEY] ? pem((char *)args[A_TLSKEY]) : NULL;
        if (!crt || !key) err = "TLSCERT and TLSKEY: readable PEM files, at most 16 KB";
    }
    token[0] = 0;
    if (!err && args[A_TOKENFILE] && token_file((char *)args[A_TOKENFILE], token)) err = "TOKENFILE: not readable, or empty";
    before = AvailMem(MEMF_ANY);
    if (!err && !(McpLibBase = OpenLibrary("mcp.library", 0))) err = "no mcp.library";
    if (!err) {
        struct TagItem t[] = {
            { MCPA_Small, args[A_SMALL] ? TRUE : FALSE },
            { MCPA_Address, (IPTR)ip[0] << 24 | ip[1] << 16 | ip[2] << 8 | ip[3] },
            { MCPA_Port, (IPTR)port },
            { args[A_HOST] ? MCPA_HostName : TAG_IGNORE, args[A_HOST] },
            { MCPA_RunMs, args[A_RUNMS] ? (IPTR)*(LONG *)args[A_RUNMS] : 30000 },
            { MCPA_Name, (IPTR)"aros-mcp" },
            { MCPA_Version, (IPTR)"0.1" },
            { MCPA_Instructions, (IPTR)"Read-only information about an AROS system." },
            { MCPA_MaxTools, 4 },
            { MCPA_SchemaNodes, 64 },
            { args[A_PUBLISH] ? MCPA_Publish : TAG_IGNORE, args[A_PUBLISH] },
            { MCPA_PublishPlain, args[A_PLAIN] ? TRUE : FALSE },
            { crt ? MCPA_TlsCert : TAG_IGNORE, (IPTR)crt },
            { key ? MCPA_TlsKey : TAG_IGNORE, (IPTR)key },
            { MCPA_HandshakeMs, args[A_HANDSHAKEMS] ? (IPTR)*(LONG *)args[A_HANDSHAKEMS] : 10000 },
            { MCPA_Legacy, args[A_NOLEGACY] ? FALSE : TRUE },
            { token[0] ? MCPA_AuthToken : TAG_IGNORE, (IPTR)token },
            { MCPA_AuthPlain, args[A_PLAINAUTH] ? TRUE : FALSE },
            { MCPA_Error, (IPTR)&err },
            { TAG_DONE, 0 }
        };
        ep = McpEpCreate(t);
        if (crt) { FreeVec(crt); crt = NULL; }     /* copied into the endpoint's block */
        if (key) { FreeVec(key); key = NULL; }
        token_wipe(token);                          /* copied into the endpoint's block */
    }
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
        if (args[A_TOKENFILE]) printf("auth: bearer, refused %lu\n", (unsigned long)McpEpQuery(ep, MCPE_AUTH_REFUSED));
        if (McpEpQuery(ep, MCPE_TLS))
            printf("tls: handshakes %lu, failed %lu, refused at the limit %lu; arena reserved %lu, peak %lu\n",
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_HANDSHAKES), (unsigned long)McpEpQuery(ep, MCPE_TLS_FAILED),
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_REFUSED), (unsigned long)McpEpQuery(ep, MCPE_TLS_RESERVED),
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_PEAK));
        if (args[A_PUBLISH]) printf("dnssd: registrations %lu, lost %lu, announced names refused as Host %lu, own follows begun %lu, still open %lu\n",
                                    (unsigned long)McpEpQuery(ep, MCPE_REGISTRATIONS), (unsigned long)McpEpQuery(ep, MCPE_PUBLISH_LOST),
                                    (unsigned long)McpEpQuery(ep, MCPE_HOST_REFUSED), (unsigned long)McpEpQuery(ep, MCPE_FOLLOWS),
                                    (unsigned long)McpEpQuery(ep, MCPE_FOLLOWS_OPEN));
    } else if (!err && !ep) err = "cannot create the endpoint";
    if (ep && !McpEpDispose(ep)) printf("mcpserver: endpoint not disposed\n");
    if (crt) FreeVec(crt);
    if (key) FreeVec(key);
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
#define TEMPLATE "EXPOSE/M,LISTEN/K,PORT/K/N,HOST/K,RUNMS/K/N,PUBLISH/K,SMALL/S,PLAIN/S,NOLEGACY/S,TEST/S,TOKENFILE/K,PLAINAUTH/S,TLSCERT/K,TLSKEY/K,HANDSHAKEMS/K/N"
#else
#define TEMPLATE "EXPOSE/M,LISTEN/K,PORT/K/N,HOST/K,RUNMS/K/N,PUBLISH/K,SMALL/S,PLAIN/S,NOLEGACY/S,TEST/S,TOKENFILE/K,PLAINAUTH/S"
#endif
enum { A_EXPOSE, A_LISTEN, A_PORT, A_HOST, A_RUNMS, A_PUBLISH, A_SMALL, A_PLAIN, A_NOLEGACY, A_TEST, A_TOKENFILE, A_PLAINAUTH,
       A_TLSCERT, A_TLSKEY, A_HANDSHAKEMS, A_COUNT };

#ifdef MCP_TLS
/* A PEM file, whole and NUL-terminated, at most 16 KB; FreeVec it. */
static char *pem(const char *path)
{
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    char *b = NULL;
    LONG n;
    if (!f) return NULL;
    if ((b = AllocVec(16385, MEMF_ANY)) && (n = Read(f, b, 16384)) > 0 && n < 16384) b[n] = 0;
    else if (b) { FreeVec(b); b = NULL; }
    Close(f);
    return b;
}
#endif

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
    char token[TOKEN_CAP];
    char h[3][64];
    mcp_publish pub;
    unsigned long before, i;
    unsigned ip[4] = { 127, 0, 0, 1 };
    int rc = 20, port;

    if (!rd) { PrintFault(IoErr(), "mcpserver"); return 20; }
    port = args[A_PORT] ? (int)*(LONG *)args[A_PORT] : 8765;
    if (args[A_LISTEN] &&
        (sscanf((char *)args[A_LISTEN], "%u.%u.%u.%u", &ip[0], &ip[1], &ip[2], &ip[3]) != 4 ||
         ip[0] > 255 || ip[1] > 255 || ip[2] > 255 || ip[3] > 255))
        err = "bad LISTEN address";
    if (port < 1 || port > 65535) err = "bad PORT";
    server.no_legacy = args[A_NOLEGACY] != 0;
    token[0] = 0;
    if (!err && args[A_TOKENFILE] && token_file((char *)args[A_TOKENFILE], token)) err = "TOKENFILE: not readable, or empty";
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
        if (args[A_HOST]) {
            snprintf(h[2], sizeof h[2], "%.50s:%d", (char *)args[A_HOST], port);
            hosts[2] = h[2];
        }
        memset(&cfg, 0, sizeof cfg);
        cfg.ip = (uint32_t)ip[0] << 24 | ip[1] << 16 | ip[2] << 8 | ip[3];
        cfg.port = (uint16_t)port;
        cfg.http.path = "/mcp";
        cfg.http.hosts = hosts;
        cfg.read_ms = cfg.write_ms = 10000;
        cfg.run_ms = args[A_RUNMS] ? *(LONG *)args[A_RUNMS] : 30000;
        cfg.rate = 50;
        cfg.burst = 100;
        if (token[0]) cfg.http.bearer = token;      /* the loop checks it, and refuses plaintext */
        cfg.auth_plain = args[A_PLAINAUTH] != 0;
        memset(&pub, 0, sizeof pub);
        pub.name = (const char *)args[A_PUBLISH];
        pub.port = port;
        pub.hosts = &hosts[args[A_HOST] ? 3 : 2];  /* from the first free slot: the list ends at a NULL */
        pub.slots = 5;
        pub.plain = args[A_PLAIN] != 0;
#ifdef MCP_TLS
        mcp_tls *tls = NULL;
        void *tmem = NULL;
        if (args[A_TLSCERT]) {
            char *crt = pem((char *)args[A_TLSCERT]), *key = args[A_TLSKEY] ? pem((char *)args[A_TLSKEY]) : NULL;
            size_t n = mcp_tls_size(prof->conns, 0);
            if (!crt || !key) err = "TLSCERT or TLSKEY unreadable (PEM, at most 16 KB)";
            else if (!(tmem = AllocVec(n, MEMF_ANY))) err = "no memory for TLS";
            else if (!(err = mcp_tls_init(tmem, n, prof->conns, 0, crt, key, &tls))) cfg.tls = mcp_tls_transport(tls);
            cfg.handshake_ms = args[A_HANDSHAKEMS] ? *(LONG *)args[A_HANDSHAKEMS] : 10000;
            if (crt) FreeVec(crt);
            if (key) FreeVec(key);
        }
        pub.tls = tls != NULL;
        if (!err)
#endif
        err = mcp_loop_init(mem, mcp_loop_size(prof), prof, &cfg, &server, &loop);
        if (!err) rc = mcp_loop_run(loop, &net, ready, args[A_PUBLISH] ? &pub : NULL);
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
            if (args[A_TOKENFILE]) printf("auth: bearer, refused %lu\n", loop->n_auth_refused);
        }
    }
    token_wipe(token);
    if (mem) FreeVec(mem);
    if (!err) printf("memory before %lu after %lu\n", before, (unsigned long)AvailMem(MEMF_ANY));
    if (err) printf("mcpserver: %s\n", err);
    FreeArgs(rd);
    return rc ? 20 : 0;
}
#endif
