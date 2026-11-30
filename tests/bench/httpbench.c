/* httpbench IP PORT TOOL [calls] - latency of whole HTTP calls (model A's unit). */
#include "../../src/net/mcp_call.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    static char req[2048], buf[8192];
    static mcp_node nodes[256];
    char h[64];
    mcp_peer p = { "bench", "0", h, "/mcp" };
    unsigned a, b, c, d;
    int n = argc > 4 ? atoi(argv[4]) : 50, i, bad = 0;
    size_t len;
    uint32_t t;
    if (argc < 4 || sscanf(argv[1], "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || !plat_init()) return 20;
    sprintf(h, "%.20s:%.5s", argv[1], argv[2]);
    len = mcp_client_request(&p, 1, "tools/call", argv[3], NULL, NULL, -1, req, sizeof req);
    t = plat_ms();
    for (i = 0; i < n; i++) {
        mcp_rx rx;
        mcp_doc dd;
        int node;
        mcp_rx_init(&rx, 1, buf, sizeof buf, nodes, 256);
        if (mcp_call(a << 24 | b << 16 | c << 8 | d, (uint16_t)atoi(argv[2]), req, len, &rx, 20000) || mcp_rx_answer(&rx, &dd, &node) != MCP_C_RESULT) bad++;
    }
    t = plat_ms() - t;
    printf("A   %8.1f us/call over HTTP, %d bad\n", (double)t * 1000 / n, bad);
    plat_done();
    return 0;
}
