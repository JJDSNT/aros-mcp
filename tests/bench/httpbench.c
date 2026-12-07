/* httpbench IP PORT TOOL [calls] - latency of whole HTTP calls (model A's unit). */
#include "../../src/net/mcp_call.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    static char req[2048], buf[8192];
    static mcp_node nodes[256];
    static plat net;
    char h[64];
    mcp_peer p = { "bench", "0", h, "/mcp" , 0, NULL, NULL, NULL };
    unsigned a, b, c, d;
    int n = argc > 4 ? atoi(argv[4]) : 50, i, bad = 0;
    size_t len;
    uint32_t t, worst = 0;
    if (argc < 4 || sscanf(argv[1], "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || !plat_init(&net)) return 20;
    sprintf(h, "%.20s:%.5s", argv[1], argv[2]);
    len = mcp_client_request(&p, 1, "tools/call", argv[3], NULL, NULL, -1, req, sizeof req);
    t = plat_ms(&net);
    for (i = 0; i < n; i++) {
        mcp_rx rx;
        mcp_doc dd;
        int node, rc;
        uint32_t t1 = plat_ms(&net), dt;
        mcp_rx_init(&rx, 1, buf, sizeof buf, nodes, 256);
        rc = mcp_call(&net, a << 24 | b << 16 | c << 8 | d, (uint16_t)atoi(argv[2]), req, len, &rx, argc > 5 ? atoi(argv[5]) : 20000);
        dt = plat_ms(&net) - t1;
        if (dt > worst) worst = dt;
        if (rc || mcp_rx_answer(&rx, &dd, &node) != MCP_C_RESULT) {
            bad++;
            if (bad <= 6 || dt > 500) printf("call %d: rc %d status %d after %lu ms\n", i, rc, rx.status, (unsigned long)dt);
        }
    }
    t = plat_ms(&net) - t;
    printf("A   %8.1f us/call over HTTP, %d of %d bad, worst %lu ms\n", (double)t * 1000 / n, bad, n, (unsigned long)worst);
    plat_done(&net);
    return 0;
}
