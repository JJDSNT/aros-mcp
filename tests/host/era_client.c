/* era_client PORT MODE TIMEOUT_MS CANCEL_MS STEP... - ISSUE-0021 D2: one client call, kept across
 * runs (its mcp_era: era, legacy session, counters), against 127.0.0.1:PORT. MODE: auto, modern or
 * legacy. CANCEL_MS > 0: another thread stops each run after that time (plat_stop). A STEP is
 *   list | call:TOOL:ARGS | method:NAME | sleep:MS
 * One line a run:
 *   step=K rc=N kind=K status=S era=E probes=P inits=I sent=0|1 elapsed=MS answer=...
 * With MCP_TLS: ERA_TLSCA (a PEM file) and ERA_TLSNAME make every run TLS (a new client a run).
 * ERA_TOKEN_FILE: a Bearer token (ADR 015) sent on every request; a 401 is rc AUTH. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "../../src/net/mcp_call.h"
#ifdef MCP_TLS
#include "../../src/net/mcp_tls.h"
#endif
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static plat P;
static long cancel_ms;
static volatile int done;

static void *canceller(void *v)
{
    long waited = 0;
    (void)v;
    while (!done && waited < cancel_ms) { usleep(5000); waited += 5; }
    if (!done) plat_stop(&P);
    return NULL;
}

#ifdef MCP_TLS
static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
    b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}
#endif

int main(int argc, char **argv)
{
    static char req[8192], ans[65536], lst[65536], tool[128], args[2048];
    static mcp_node nodes[2048], lnodes[2048];
    static mcp_era era;
    char host[64];
    mcp_peer peer = { "era_client", "0", host, "/mcp", 0, NULL, NULL, NULL };
    mcp_run r;
    int k, port;
#ifdef MCP_TLS
    char *ca = getenv("ERA_TLSCA") ? slurp(getenv("ERA_TLSCA")) : NULL;
    void *tmem = NULL;
    size_t tsize = 0;
#endif
    if (argc < 5) { printf("usage: era_client PORT MODE TIMEOUT_MS CANCEL_MS STEP...\n"); return 2; }
    port = atoi(argv[1]);
    era.mode = !strcmp(argv[2], "modern") ? MCP_ERA_MODERN : !strcmp(argv[2], "legacy") ? MCP_ERA_LEGACY : MCP_ERA_UNKNOWN;
    cancel_ms = atol(argv[4]);
    signal(SIGPIPE, SIG_IGN);
    snprintf(host, sizeof host, "%s:%d", getenv("ERA_TLSNAME") ? getenv("ERA_TLSNAME") : "127.0.0.1", port);
    memset(&r, 0, sizeof r);
    r.p = &P;
    r.ip = 0x7F000001u;
    r.port = (uint16_t)port;
    r.peer = &peer;
    r.era = &era;
    r.timeout = atol(argv[3]);
    {   /* ADR 015: ERA_TOKEN_FILE, a Bearer token sent on every request */
        static char token[300];
        FILE *tf = getenv("ERA_TOKEN_FILE") ? fopen(getenv("ERA_TOKEN_FILE"), "r") : NULL;
        if (tf && fgets(token, sizeof token, tf)) { token[strcspn(token, "\r\n")] = 0; peer.bearer = token; }
        if (tf) fclose(tf);
    }
    r.req = req; r.reqcap = sizeof req;
    r.ans = ans; r.anscap = sizeof ans; r.nodes = nodes; r.ncap = 2048;
    r.lst = lst; r.lstcap = sizeof lst; r.lnodes = lnodes; r.lncap = 2048;
#ifdef MCP_TLS
    if (ca) { tsize = mcp_tls_size(1, 0); tmem = malloc(tsize); }
#endif
    for (k = 5; k < argc; k++) {
        const char *s = argv[k], *method = "tools/list", *t = NULL, *a = NULL;
        pthread_t th;
        int rc;
        mcp_span text = { "", 0 };
#ifdef MCP_TLS
        mcp_tls *tl = NULL;
#endif
        if (!strncmp(s, "sleep:", 6)) { usleep((useconds_t)atol(s + 6) * 1000); continue; }
        if (!strncmp(s, "method:", 7)) method = s + 7;
        else if (!strncmp(s, "call:", 5)) {
            const char *c = strchr(s + 5, ':');
            size_t n = c ? (size_t)(c - s - 5) : strlen(s + 5);
            if (n >= sizeof tool) return 2;
            memcpy(tool, s + 5, n);
            tool[n] = 0;
            snprintf(args, sizeof args, "%s", c ? c + 1 : "{}");
            method = "tools/call";
            t = tool;
            a = args;
        }
        if (!plat_init(&P)) { printf("plat\n"); return 1; }
#ifdef MCP_TLS
        r.tls = NULL;
        if (ca) {
            const char *why = mcp_tls_client_init(tmem, tsize, 0, ca, &tl);
            if (why || mcp_tls_client_name(tl, getenv("ERA_TLSNAME") ? getenv("ERA_TLSNAME") : "127.0.0.1")) {
                printf("tls: %s\n", why ? why : "name");
                return 1;
            }
            r.tls = mcp_tls_transport(tl);
        }
#endif
        done = 0;
        if (cancel_ms > 0) pthread_create(&th, NULL, canceller, NULL);
        rc = mcp_run_call(&r, method, t, a);
        done = 1;
        if (cancel_ms > 0) pthread_join(th, NULL);
        if (rc == MCP_CALL_OK && r.kind != MCP_C_INVALID) text = mcp_json_raw(&r.doc, r.node);
        printf("step=%d rc=%d kind=%d status=%d era=%d probes=%lu inits=%lu sent=%d elapsed=%lu why=%d fallbacks=%lu "
               "pstatus=%d pcode=%ld resets=%lu rwhy=%d rstatus=%d rcode=%ld answer=%.*s\n",
               k - 4, rc, r.kind, r.status, era.era, era.probes, era.inits, r.sent, (unsigned long)r.elapsed,
               era.why, era.fallbacks, era.probe_status, era.probe_code, era.resets, era.reset_why, era.reset_status,
               era.reset_code, (int)(text.n > 400 ? 400 : text.n), text.p);
        fflush(stdout);
#ifdef MCP_TLS
        if (tl) {
            if (mcp_tls_in_use(tl) > 2048) printf("tls arena not back: %lu\n", (unsigned long)mcp_tls_in_use(tl));
            mcp_tls_free(tl);
        }
#endif
        plat_done(&P);
    }
#ifdef MCP_TLS
    if (ca) printf("tls instances left %d\n", mcp_tls_instances());
    free(tmem);
    free(ca);
#endif
    return 0;
}
