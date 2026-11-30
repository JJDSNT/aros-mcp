/* Starts and stops the whole server loop many times in one program and
 * reports the memory balance of each round. */
#include "../../src/net/mcp_loop.h"
#include "../../src/net/mcp_call.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "hello");
    return 0;
}
static mcp_node sn[8];
static mcp_tool tool = { "hello", NULL, "Says hello", "{\"type\":\"object\"}", sn, 8, 1, 1, hello, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server srv = { "looptest", "0", NULL, table, 1, 0, NULL, 0, NULL };
static struct Task *me;
static void ready(void *v) { (void)v; Signal(me, SIGBREAKF_CTRL_C); }

int main(void)
{
    static const char *hosts[] = { "127.0.0.1:8766", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8766, { "/mcp", NULL, hosts, MCP_LOOP_BODY }, 2, 1000, 1000, 1000, 0, 0 };
    int round, i, bad = 0;
    me = FindTask(NULL);
    if (mcp_server_add_tool(&srv, &tool) || !plat_init()) return 20;
    for (round = 0; round < 5; round++) {
        long before, after;
        Delay(20);
        before = (long)AvailMem(MEMF_ANY);
        for (i = 0; i < 20; i++) {
            mcp_loop *l = AllocVec(sizeof *l, MEMF_ANY | MEMF_CLEAR);
            if (!l || mcp_loop_run(l, &cfg, &srv, ready, NULL)) bad++;
            FreeVec(l);
        }
        Delay(20);
        after = (long)AvailMem(MEMF_ANY);
        printf("loop x20: %ld bytes, %d bad\n", after - before, bad);
    }
    plat_done();
    return bad != 0;
}
