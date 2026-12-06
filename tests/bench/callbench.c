/* callbench PORT TOOL [calls] [lookup] - latency of whole HTTP calls made through mcp.library's
 * client (ISSUE-0012 L6), to compare with httpbench (the linked client). One request per call, as
 * httpbench, unless "lookup": then each call looks the tool's schema up first, as mcpcall does. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <proto/exec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct Library *McpLibBase;
int main(int argc, char **argv)
{
    int n = argc > 3 ? atoi(argv[3]) : 50, i, bad = 0, lookup = argc > 4 && !strcmp(argv[4], "lookup");
    unsigned long total = 0, worst = 0;
    APTR c;
    if (argc < 3 || !(McpLibBase = OpenLibrary("mcp.library", 0))) return 20;
    {
        struct TagItem t[] = { { MCPC_Port, (IPTR)atoi(argv[1]) }, { MCPC_Name, (IPTR)"bench" }, { MCPC_TimeoutMs, 20000 },
                               { MCPC_Answer, 8192 }, { MCPC_Nodes, 256 }, { MCPC_List, lookup ? 8192 : 0 },
                               { MCPC_ListNodes, lookup ? 256 : 0 }, { TAG_DONE, 0 } };
        c = McpCallCreate(t);
    }
    for (i = 0; c && i < n; i++) {
        LONG rc = McpCallRun(c, "tools/call", argv[2], NULL);
        unsigned long dt = (unsigned long)McpCallQuery(c, MCPQC_ELAPSED);
        total += dt;
        if (dt > worst) worst = dt;
        if (rc != MCPR_OK || McpCallQuery(c, MCPQC_KIND) != 1) bad++;
    }
    printf("L%s %8.1f us/call through mcp.library, %d of %d bad, worst %lu ms\n", lookup ? "+" : " ",
           n ? (double)total * 1000 / n : 0.0, bad, n, worst);
    McpCallDispose(c);
    CloseLibrary(McpLibBase);
    return 0;
}
