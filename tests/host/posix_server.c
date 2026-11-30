/* The real server loop on the test host. posix_server PORT [RUN_MS] */
#define _GNU_SOURCE
#include "fixture.h"
#include "../../src/net/mcp_loop.h"
#include <stdio.h>
#include <stdlib.h>

static int fx_sleep(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int64_t ms = 0;
    (void)u;
    mcp_json_int(a, mcp_json_get(a, n, "ms"), &ms);
    for (; ms > 0; ms -= 10) {
        if (tok->cancelled(tok->ctx)) {
            fprintf(stderr, "sleep cancelled\n");
            *err = "cancelled";
            return 1;
        }
        plat_sleep(10);
    }
    mcp_w_cstr(w, "slept");
    return 0;
}

static mcp_node sn[32];
static mcp_tool t_sleep = { "sleep", NULL, "Waits",
    "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
    sn, 32, 1, 1, fx_sleep, NULL, { 0, 0, 0 } };
static mcp_tool *table[16];
static mcp_loop loop;

int main(int argc, char **argv)
{
    char h1[32], h2[32];
    const char *hosts[] = { h1, h2, NULL };
    int port = argc > 1 ? atoi(argv[1]) : 8765, rc;
    mcp_loop_config cfg = { 0x7F000001u, (uint16_t)port, { "/mcp", NULL, hosts, MCP_LOOP_BODY }, 2, 3000,
                            argc > 2 ? atoi(argv[2]) : 30000, 3000, 2000, 2000 };
    const char *err;
    sprintf(h1, "127.0.0.1:%d", port);
    sprintf(h2, "localhost:%d", port);
    fx.tools = table;
    fx.tool_cap = 16;
    err = fx_init(8);
    if (!err) err = mcp_server_add_tool(&fx, &t_sleep);
    if (err || !plat_init()) { fprintf(stderr, "%s\n", err ? err : "plat"); return 1; }
    rc = mcp_loop_run(&loop, &cfg, &fx, NULL, NULL);
    fprintf(stderr, "loop rc=%d done=%lu cancelled=%lu timeout=%lu refused=%lu\n", rc, loop.n_done,
            loop.n_cancelled, loop.n_timeout, loop.n_refused);
    plat_done();
    return rc;
}
