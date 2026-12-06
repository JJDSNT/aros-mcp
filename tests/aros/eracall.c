/* eracall IP PORT MODE [CAFILE NAME] - ISSUE-0021 D3: one call through mcp.library, kept across
 * runs, in MODE (auto, modern or legacy; MCPC_Era), plain or TLS (CAFILE: the trusted authority,
 * NAME: the name verified). Runs tools/list, then tools/call list_volumes three times, then 5 more
 * calls for the memory. One line a run:
 *   run=N outcome=O kind=K effect=F status=S era=E probes=P inits=I answer=...
 * and a last line: memory before, after. A last argument ROUNDS=N: N more runs, free memory every 5. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *McpLibBase;

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)n + 1)) != NULL) {
        if (fread(b, 1, (size_t)n, f) == (size_t)n) b[n] = 0;
        else { free(b); b = NULL; }
    }
    fclose(f);
    return b;
}

static void run(APTR c, int k, const char *method, const char *tool)
{
    LONG rc = McpCallRun(c, method, tool, tool ? "{}" : NULL);
    const char *text = "";
    ULONG len = 0;
    if (rc == MCPR_OK) McpCallAnswer(c, &text, &len);
    printf("run=%d outcome=%ld kind=%lu effect=%lu status=%lu era=%lu probes=%lu inits=%lu answer=%.*s\n", k, (long)rc,
           (unsigned long)McpCallQuery(c, MCPQC_KIND), (unsigned long)McpCallQuery(c, MCPQC_EFFECT),
           (unsigned long)McpCallQuery(c, MCPQC_STATUS), (unsigned long)McpCallQuery(c, MCPQC_ERA),
           (unsigned long)McpCallQuery(c, MCPQC_PROBES), (unsigned long)McpCallQuery(c, MCPQC_INITS),
           (int)(len > 200 ? 200 : len), text);
}

int main(int argc, char **argv)
{
    unsigned a, b, cc, d;
    ULONG ip, mode, before, after;
    char *ca = NULL;
    const char *why = NULL;
    APTR c;
    int i;
    if (argc < 4 || sscanf(argv[1], "%u.%u.%u.%u", &a, &b, &cc, &d) != 4) { printf("usage: eracall IP PORT MODE [CAFILE NAME]\n"); return 20; }
    ip = (ULONG)a << 24 | (ULONG)b << 16 | (ULONG)cc << 8 | d;
    mode = !strcmp(argv[3], "modern") ? MCPC_ERA_MODERN : !strcmp(argv[3], "legacy") ? MCPC_ERA_LEGACY : MCPC_ERA_AUTO;
    if (argc > 5 && strncmp(argv[4], "ROUNDS=", 7) && !(ca = slurp(argv[4]))) { printf("no CA file\n"); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    {
        struct TagItem t[] = { { MCPC_Address, ip }, { MCPC_Port, (IPTR)atoi(argv[2]) }, { MCPC_Era, mode },
                               { MCPC_Name, (IPTR)"eracall" }, { MCPC_TimeoutMs, 30000 },
                               { ca ? MCPC_TlsCA : TAG_IGNORE, (IPTR)ca }, { ca ? MCPC_TlsName : TAG_IGNORE, (IPTR)(ca ? argv[5] : "") },
                               { MCPC_Error, (IPTR)&why }, { TAG_DONE, 0 } };
        c = McpCallCreate(t);
    }
    free(ca);
    if (!c) { printf("create: %s\n", why ? why : "?"); CloseLibrary(McpLibBase); return 20; }
    run(c, 1, "tools/list", NULL);
    for (i = 2; i <= 4; i++) run(c, i, "tools/call", "list_volumes");
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 5; i++) McpCallRun(c, "tools/call", "list_volumes", "{}");
    after = AvailMem(MEMF_ANY);
    if (argc > 4 && !strncmp(argv[argc - 1], "ROUNDS=", 7)) {     /* a longer loop: free memory every 5 runs */
        int n = atoi(argv[argc - 1] + 7), k;
        for (k = 0; k < n; k++) {
            McpCallRun(c, "tools/call", "list_volumes", "{}");
            if (k % 5 == 4) printf("after %d more runs: free %lu\n", k + 1, (unsigned long)AvailMem(MEMF_ANY));
        }
    }
    printf("memory before %lu after %lu, probes %lu inits %lu\n", (unsigned long)before, (unsigned long)after,
           (unsigned long)McpCallQuery(c, MCPQC_PROBES), (unsigned long)McpCallQuery(c, MCPQC_INITS));
    McpCallDispose(c);
    CloseLibrary(McpLibBase);
    return 0;
}
