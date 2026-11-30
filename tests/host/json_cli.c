/* Reads one JSON text on stdin; prints OK <int-class> [value], SYNTAX or LIMIT. */
#include "../../src/core/mcp_json.h"
#include <stdio.h>
#include <stdlib.h>
int main(void)
{
    static char b[1 << 20];
    static mcp_node n[60000];
    mcp_doc d;
    int64_t v = 0;
    int r = mcp_json_parse(b, fread(b, 1, sizeof b, stdin), n, 60000, &d);
    if (r) { puts(r == MCP_JSON_LIMIT ? "LIMIT" : "SYNTAX"); return 0; }
    if (n[0].type != MCP_J_NUM) { puts("OK"); return 0; }
    r = mcp_json_int(&d, 0, &v);
    printf("OK %d %lld\n", r, (long long)v);
    return 0;
}
