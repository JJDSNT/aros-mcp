/* mcpcall IP PORT PATH METHOD [TOOL [ARGS-JSON]] - one MCP request; prints the
 * result. Exit 0 result, 5 error answer, 10 transport or protocol failure. */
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
static const char version[] __attribute__((used)) = "\0$VER: mcpcall 0.1 (30.11.2026)";
#endif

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
                                 "tool definition rejected", "no dnssd", "TLS refused" };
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
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    {
        struct TagItem t[] = { { MCPC_Address, ip }, { MCPC_Port, (IPTR)atoi(argv[2]) }, { MCPC_Path, (IPTR)argv[3] },
                               { MCPC_Name, (IPTR)"mcpcall" }, { MCPC_Version, (IPTR)"0.1" }, { MCPC_TimeoutMs, (IPTR)timeout },
                               { ca ? MCPC_TlsCA : TAG_IGNORE, (IPTR)ca }, { tlsname ? MCPC_TlsName : TAG_IGNORE, (IPTR)tlsname },
                               { MCPC_Error, (IPTR)&err }, { TAG_DONE, 0 } };
        c = McpCallCreate(t);
    }
    free(ca);                       /* copied into the call */
    if (!c) { printf("FAILED: %s\n", err ? err : "no call"); CloseLibrary(McpLibBase); return 20; }
    rc = McpCallRun(c, argv[4], argc > 5 ? argv[5] : NULL, argc > 6 ? argv[6] : NULL);
    if (getenv("MCP_ELAPSED")) printf("ELAPSED %lu\n", (unsigned long)McpCallQuery(c, MCPQC_ELAPSED));
    kind = (int)McpCallQuery(c, MCPQC_KIND);
    if (rc == MCPR_BADARGS) printf("bad arguments\n");
    else if (rc == MCPR_REJECTED) printf("tool definition rejected\n");
    else if (rc == MCPR_TLS) printf("FAILED: %s\n", McpCallQuery(c, MCPQC_TLS_WHY) ? (const char *)McpCallQuery(c, MCPQC_TLS_WHY) : why[rc]);
    else if (rc != MCPR_OK) printf("FAILED: %s (HTTP %d)\n", rc >= 0 && rc <= 13 ? why[rc] : "?", (int)McpCallQuery(c, MCPQC_STATUS));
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
                                 "protocol error", "answer too large" };
    static char req[8192], buf[65536];
    static mcp_node nodes[2048], sn[2048];
    static char sbuf_[65536];
    static plat net;
    char host[64];
    mcp_peer peer = { "mcpcall", "0.1", host, NULL };
    mcp_rx rx, lrx;
    mcp_doc d, ld;
    const mcp_doc *schema = NULL;
    int node, snode = -1, rc, kind, tool_ok = 1;
    const char *tool, *args;
    size_t n;
    uint32_t ip, started;
    long timeout = 35000;

    if (argc < 5 || !parse_ip(argv[1], &ip)) {
        printf("usage: mcpcall IP PORT PATH METHOD [TOOL [ARGS]]\n");
        return 20;
    }
    if (getenv("MCP_TIMEOUT")) timeout = atol(getenv("MCP_TIMEOUT"));
    if (getenv("MCP_TLSCA")) { printf("FAILED: TLS only through mcp.library\n"); return 20; }
    sprintf(host, "%.20s:%.5s", argv[1], argv[2]);
    peer.path = argv[3];
    tool = argc > 5 ? argv[5] : NULL;
    args = argc > 6 ? argv[6] : NULL;
    if (!plat_init(&net)) { printf("no network\n"); return 20; }

    if (tool) {
        /* The schema says which parameters must be mirrored into headers. */
        int page;
        n = mcp_client_list(&peer, 1, NULL, -1, req, sizeof req);
        /* Bounded: a server that never ends its list is not followed for ever. */
        for (page = 0; n && page < 64 && !schema; page++) {
            int list, t;
            mcp_rx_init(&lrx, 1, sbuf_, sizeof sbuf_, sn, 2048);
            rc = mcp_call(&net, ip, (uint16_t)atoi(argv[2]), req, n, &lrx, timeout);
            if (rc != MCP_CALL_OK || mcp_rx_answer(&lrx, &ld, &node) != MCP_C_RESULT) break;
            n = mcp_client_list(&peer, 1, &ld, node, req, sizeof req);
            list = mcp_json_get(&ld, node, "tools");
            if (list >= 0 && ld.nodes[list].type == MCP_J_ARR)
                for (t = list + 1; t < ld.nodes[list].end; t = ld.nodes[t].end)
                    if (mcp_json_str_eq(&ld, mcp_json_get(&ld, t, "name"), tool, strlen(tool))) {
                        tool_ok = mcp_client_tool_ok(&ld, t);
                        schema = &ld;
                        snode = mcp_json_get(&ld, t, "inputSchema");
                    }
        }
        if (!tool_ok) { printf("tool definition rejected\n"); plat_done(&net); return 10; }
    }
    n = mcp_client_request(&peer, 2, argv[4], tool, args, schema, snode, req, sizeof req);
    if (!n) { printf("bad arguments\n"); plat_done(&net); return 20; }
    mcp_rx_init(&rx, 2, buf, sizeof buf, nodes, 2048);
    started = plat_ms(&net);
    rc = mcp_call(&net, ip, (uint16_t)atoi(argv[2]), req, n, &rx, timeout);
    if (getenv("MCP_ELAPSED")) printf("ELAPSED %lu\n", (unsigned long)(plat_ms(&net) - started));
    plat_done(&net);
    if (rc != MCP_CALL_OK) { printf("FAILED: %s (HTTP %d)\n", why[rc], rx.status); return 10; }
    kind = mcp_rx_answer(&rx, &d, &node);
    if (kind == MCP_C_INVALID) { printf("FAILED: invalid answer (HTTP %d)\n", rx.status); return 10; }
    {
        mcp_span s = mcp_json_raw(&d, node);
        printf("%s: %.*s\n", kind == MCP_C_RESULT ? "RESULT" : "ERROR", (int)s.n, s.p);
    }
    return kind == MCP_C_RESULT ? 0 : 5;
}
#endif
