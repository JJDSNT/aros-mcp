/* mcpcall IP PORT PATH METHOD [TOOL [ARGS-JSON]] - one MCP request; prints the
 * result. Exit 0 result, 5 error answer, 10 transport or protocol failure.
 * MCP_TOKENFILE (ADR 015): a file whose first line is the endpoint's Bearer token, sent on every
 * request; never printed. A refusal is "FAILED: the server refused the token (HTTP 401)". */
#include "mcp_build.h"
#ifdef MCP_VIA_LIB
#include "../lib/mcplib_priv.h"
#include <proto/exec.h>
#else
#include "../net/mcp_call.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __AROS__
static const char version[] __attribute__((used)) = MCP_VER("mcpcall 0.1 (30.11.2026)");
#endif

/* MCP_ERA (ISSUE-0021): auto (default), modern or legacy; 0 for auto or unknown. */
static int era_mode(const char *s)
{
    if (!s) return 0;
    return !strcmp(s, "modern") ? 1 : !strcmp(s, "legacy") ? 2 : 0;
}

static const char *era_name(int mode) { return mode == 1 ? "modern" : mode == 2 ? "legacy" : "auto"; }

/* MCPQC_ERA_WHY / mcp_era.why: the same numbers (MCPC_WHY_*, MCP_WHY_*) */
static const char *why_name(int w)
{
    static const char *const n[] = { "none", "configured", "discovered", "fallback-version", "fallback-error", "fallback-http" };
    return w >= 0 && w < 6 ? n[w] : "?";
}

/* MCP_TOKENFILE's first line into buf; 0 none asked, 1 read, -1 unreadable or empty */
static int token_file(char *buf, size_t cap)
{
    const char *p = getenv("MCP_TOKENFILE");
    FILE *f;
    size_t n;
    if (!p) return 0;
    if (!(f = fopen(p, "r"))) return -1;
    setvbuf(f, NULL, _IONBF, 0);    /* no copy of the token left in stdio's buffer */
    if (!fgets(buf, (int)cap, f)) buf[0] = 0;
    fclose(f);
    n = strcspn(buf, "\r\n");
    buf[n] = 0;
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = 0;
    return n ? 1 : -1;
}

static int parse_ip(const char *s, uint32_t *ip)
{
    unsigned a, b, c, d;
    if (sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return 0;
    *ip = (uint32_t)a << 24 | (uint32_t)b << 16 | (uint32_t)c << 8 | (uint32_t)d;
    return 1;
}

#ifdef MCP_VIA_LIB
/* Through mcp.library (ISSUE-0012 L4): the same arguments, the same output; this program
 * links nothing of the protocol and owns no socket of its own beyond the library's.
 * TLS (ISSUE-0013 T4): MCP_TLSCA names a PEM file of trusted authorities (or the server's own
 * certificate), MCP_TLSNAME the name to verify (default: IP). */
struct Library *McpLibBase;

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n <= 65536 && fseek(f, 0, SEEK_SET) == 0 &&
        (b = malloc((size_t)n + 1)) != NULL) {
        if (fread(b, 1, (size_t)n, f) == (size_t)n) b[n] = 0;
        else { free(b); b = NULL; }
    }
    fclose(f);
    return b;
}
int main(int argc, char **argv)
{
    static const char *why[] = { "none", "ok", "cannot connect", "timeout", "cancelled", "connection closed",
                                 "protocol error", "answer too large", "bad arguments", "busy", "no network",
                                 "tool definition rejected", "no dnssd", "TLS refused", "stale era: run again",
                                 "the server's era not found", "the server refused the token" };
    static char token[300];
    int tk = token_file(token, sizeof token);
    const char *err = NULL, *text, *tlsname = getenv("MCP_TLSNAME");
    char *ca = getenv("MCP_TLSCA") ? slurp(getenv("MCP_TLSCA")) : NULL;
    ULONG len;
    uint32_t ip;
    long timeout = 35000;
    APTR c;
    LONG rc;
    int kind;
    if (argc < 5 || !parse_ip(argv[1], &ip)) {
        printf("usage: mcpcall IP PORT PATH METHOD [TOOL [ARGS]]\n");
        return 20;
    }
    if (getenv("MCP_TIMEOUT")) timeout = atol(getenv("MCP_TIMEOUT"));
    if (getenv("MCP_TLSCA") && !ca) { printf("FAILED: MCP_TLSCA unreadable\n"); return 20; }
    if (tk < 0) { printf("FAILED: MCP_TOKENFILE unreadable or empty\n"); free(ca); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    {
        struct TagItem t[] = { { MCPC_Address, ip }, { MCPC_Port, (IPTR)atoi(argv[2]) }, { MCPC_Path, (IPTR)argv[3] },
                               { MCPC_Name, (IPTR)"mcpcall" }, { MCPC_Version, (IPTR)"0.1" }, { MCPC_TimeoutMs, (IPTR)timeout },
                               { MCPC_Era, (IPTR)era_mode(getenv("MCP_ERA")) },
                               { ca ? MCPC_TlsCA : TAG_IGNORE, (IPTR)ca }, { tlsname ? MCPC_TlsName : TAG_IGNORE, (IPTR)tlsname },
                               { tk ? MCPC_AuthToken : TAG_IGNORE, (IPTR)token },
                               { MCPC_Error, (IPTR)&err }, { TAG_DONE, 0 } };
        c = McpCallCreate(t);
    }
    free(ca);                       /* copied into the call, the token too */
    { volatile char *p = token; size_t k; for (k = 0; k < sizeof token; k++) p[k] = 0; }   /* not elided */
    if (!c) { printf("FAILED: %s\n", err ? err : "no call"); CloseLibrary(McpLibBase); return 20; }
    rc = McpCallRun(c, argv[4], argc > 5 ? argv[5] : NULL, argc > 6 ? argv[6] : NULL);
    if (getenv("MCP_ELAPSED")) printf("ELAPSED %lu\n", (unsigned long)McpCallQuery(c, MCPQC_ELAPSED));
    if (getenv("MCP_SHOWERA")) {
        printf("ERA %s probes %lu inits %lu\n", McpCallQuery(c, MCPQC_ERA) == 2 ? "legacy" :
               McpCallQuery(c, MCPQC_ERA) == 1 ? "modern" : "unknown",
               (unsigned long)McpCallQuery(c, MCPQC_PROBES), (unsigned long)McpCallQuery(c, MCPQC_INITS));
        printf("ERAWHY configured %s why %s fallbacks %lu probe %lu/%ld resets %lu last %lu %lu/%ld\n",
               era_name(era_mode(getenv("MCP_ERA"))), why_name((int)McpCallQuery(c, MCPQC_ERA_WHY)),
               (unsigned long)McpCallQuery(c, MCPQC_FALLBACKS), (unsigned long)McpCallQuery(c, MCPQC_PROBE_STATUS),
               (long)McpCallQuery(c, MCPQC_PROBE_CODE), (unsigned long)McpCallQuery(c, MCPQC_RESETS),
               (unsigned long)McpCallQuery(c, MCPQC_RESET_WHY), (unsigned long)McpCallQuery(c, MCPQC_RESET_STATUS),
               (long)McpCallQuery(c, MCPQC_RESET_CODE));
    }
    kind = (int)McpCallQuery(c, MCPQC_KIND);
    if (rc == MCPR_BADARGS) printf("bad arguments\n");
    else if (rc == MCPR_REJECTED) printf("tool definition rejected\n");
    else if (rc == MCPR_TLS) printf("FAILED: %s\n", McpCallQuery(c, MCPQC_TLS_WHY) ? (const char *)McpCallQuery(c, MCPQC_TLS_WHY) : why[rc]);
    else if (rc != MCPR_OK) printf("FAILED: %s (HTTP %d)\n", rc >= 0 && rc <= 16 ? why[rc] : "?", (int)McpCallQuery(c, MCPQC_STATUS));
    else if (!kind || !McpCallAnswer(c, &text, &len)) printf("FAILED: invalid answer (HTTP %d)\n", (int)McpCallQuery(c, MCPQC_STATUS));
    else printf("%s: %.*s\n", kind == 1 ? "RESULT" : "ERROR", (int)len, text);
    McpCallDispose(c);
    CloseLibrary(McpLibBase);
    if (rc == MCPR_BADARGS) return 20;
    return rc != MCPR_OK || !kind ? 10 : kind == 1 ? 0 : 5;
}
#else
int main(int argc, char **argv)
{
    static const char *why[] = { "ok", "cannot connect", "send failed", "timeout", "break", "connection closed",
                                 "protocol error", "answer too large", "TLS", "tool definition rejected",
                                 "bad arguments", "stale era: run again", "the server's era not found",
                                 "the server refused the token" };
    static char token[300];
    int tk = token_file(token, sizeof token);
    static char req[8192], buf[65536], lst[65536];
    static mcp_node nodes[2048], lnodes[2048];
    static plat net;
    static mcp_era era;
    char host[64];
    mcp_peer peer = { "mcpcall", "0.1", host, NULL, 0, NULL, NULL, NULL };
    mcp_run r = {0};
    int rc;

    if (argc < 5 || !parse_ip(argv[1], &r.ip)) {
        printf("usage: mcpcall IP PORT PATH METHOD [TOOL [ARGS]]\n");
        return 20;
    }
    if (getenv("MCP_TLSCA")) { printf("FAILED: TLS only through mcp.library\n"); return 20; }
    if (tk < 0) { printf("FAILED: MCP_TOKENFILE unreadable or empty\n"); return 20; }
    if (tk) peer.bearer = token;
    if (!(era.mode = era_mode(getenv("MCP_ERA")) ) && getenv("MCP_ERA") && strcmp(getenv("MCP_ERA"), "auto")) {
        printf("FAILED: MCP_ERA is auto, modern or legacy\n");
        return 20;
    }
    sprintf(host, "%.20s:%.5s", argv[1], argv[2]);
    peer.path = argv[3];
    r.p = &net;
    r.port = (uint16_t)atoi(argv[2]);
    r.tls = NULL;
    r.peer = &peer;
    r.era = &era;
    r.timeout = getenv("MCP_TIMEOUT") ? atol(getenv("MCP_TIMEOUT")) : 35000;
    r.req = req; r.reqcap = sizeof req;
    r.ans = buf; r.anscap = sizeof buf; r.nodes = nodes; r.ncap = 2048;
    r.lst = lst; r.lstcap = sizeof lst; r.lnodes = lnodes; r.lncap = 2048;
    if (!plat_init(&net)) { printf("no network\n"); return 20; }
    rc = mcp_run_call(&r, argv[4], argc > 5 ? argv[5] : NULL, argc > 6 ? argv[6] : NULL);
    plat_done(&net);
    if (getenv("MCP_ELAPSED")) printf("ELAPSED %lu\n", (unsigned long)r.elapsed);
    if (getenv("MCP_SHOWERA")) {
        printf("ERA %s probes %lu inits %lu\n", era.era == MCP_ERA_LEGACY ? "legacy" :
               era.era == MCP_ERA_MODERN ? "modern" : "unknown", era.probes, era.inits);
        printf("ERAWHY configured %s why %s fallbacks %lu probe %d/%ld resets %lu last %d %d/%ld\n", era_name(era.mode),
               why_name(era.why), era.fallbacks, era.probe_status, era.probe_code, era.resets, era.reset_why,
               era.reset_status, era.reset_code);
    }
    if (rc == MCP_CALL_BADARGS) { printf("bad arguments\n"); return 20; }
    if (rc == MCP_CALL_REJECTED) { printf("tool definition rejected\n"); return 10; }
    if (rc != MCP_CALL_OK) { printf("FAILED: %s (HTTP %d)\n", why[rc], r.status); return 10; }
    if (r.kind == MCP_C_INVALID) { printf("FAILED: invalid answer (HTTP %d)\n", r.status); return 10; }
    {
        mcp_span s = mcp_json_raw(&r.doc, r.node);
        printf("%s: %.*s\n", r.kind == MCP_C_RESULT ? "RESULT" : "ERROR", (int)s.n, s.p);
    }
    return r.kind == MCP_C_RESULT ? 0 : 5;
}
#endif
