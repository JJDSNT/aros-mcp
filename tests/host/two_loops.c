/* Two endpoints in one program, each with its own plat, loop, pool and tools, and a
 * profile of its own; stopped one at a time, started again. */
#include "../../src/net/mcp_loop.h"
#include "../../src/net/mcp_call.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, u);
    return 0;
}
typedef struct { plat p; mcp_loop *l; void *mem; mcp_server s; mcp_tool t; mcp_tool *tab[1]; mcp_node sn[8]; char host[32]; const char *hosts[2]; int rc; int ready; pthread_t th; } ep;
static ep E[2];
static void on_ready(void *v) { __atomic_store_n(&((ep *)v)->ready, 1, __ATOMIC_RELEASE); }
static void *run(void *v)
{
    ep *e = v;
    e->rc = mcp_loop_run(e->l, &e->p, on_ready, e);
    return NULL;
}
static int start(int i)
{
    static char *const who[2] = { "first", "second" };
    ep *e = &E[i];
    const mcp_profile *prof = i ? &mcp_profile_small : &mcp_profile_default;
    mcp_loop_config cfg = { 0x7F000001u, (uint16_t)(18801 + i), { "/mcp", NULL, NULL, 0, NULL }, 2000, 2000, 2000, 0, 0, NULL, 0, 0, 0 };
    mcp_tool t = { who[i], NULL, "x", "{\"type\":\"object\"}", e->sn, 8, 1, 1, hello, who[i], { 0, 0, 0 }, 0 };
    const char *why;
    memset(e, 0, sizeof *e);
    e->t = t;
    e->t.schema_nodes = e->sn;
    e->s.name = who[i]; e->s.version = "0"; e->s.tools = e->tab; e->s.tool_cap = 1;
    sprintf(e->host, "127.0.0.1:%d", 18801 + i);
    e->hosts[0] = e->host;
    cfg.http.hosts = e->hosts;
    e->mem = malloc(mcp_loop_size(prof));
    if (mcp_server_add_tool(&e->s, &e->t) || (why = mcp_loop_init(e->mem, mcp_loop_size(prof), prof, &cfg, &e->s, &e->l)) != NULL || !plat_init(&e->p)) return 0;
    pthread_create(&e->th, NULL, run, e);
    while (!__atomic_load_n(&e->ready, __ATOMIC_ACQUIRE)) plat_sleep(5);
    return 1;
}
static int stop(int i)
{
    plat_stop(&E[i].p);
    pthread_join(E[i].th, NULL);
    plat_done(&E[i].p);
    free(E[i].mem);
    return E[i].rc;
}
static int call(int i, const char *tool, int big)
{
    static char req[12000], buf[20000], args[9000];
    static mcp_node nodes[256];
    plat p;
    char h[32];
    mcp_peer peer = { "t", "0", h, "/mcp" , 0, NULL, NULL, NULL };
    mcp_rx rx;
    mcp_doc d;
    int node, rc;
    size_t n;
    sprintf(h, "127.0.0.1:%d", 18801 + i);
    memset(args, 'a', sizeof args);
    memcpy(args, "{\"x\":\"", 6);
    strcpy(args + (big ? big : 8), "\"}");
    plat_init(&p);
    n = mcp_client_request(&peer, 1, "tools/call", tool, args, NULL, -1, req, sizeof req);
    mcp_rx_init(&rx, 1, buf, sizeof buf, nodes, 256);
    rc = mcp_call(&p, 0x7F000001u, (uint16_t)(18801 + i), req, n, &rx, 3000);
    plat_done(&p);
    if (rc == MCP_CALL_OK && mcp_rx_answer(&rx, &d, &node) == MCP_C_RESULT) return 200;
    return rc == MCP_CALL_CONNECT ? -1 : rx.status;
}
int main(void)
{
    int round, k, bad = 0;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
    for (round = 0; round < 3; round++) {
        CHECK(start(0) && start(1));
        for (k = 0; k < 10; k++) { CHECK(call(0, "first", 0) == 200); CHECK(call(1, "second", 0) == 200); }
        CHECK(call(0, "second", 0) != 0 && call(0, "first", 8000) == 200);
        CHECK(call(1, "second", 8000) == 413);      /* small profile: refused, and says so */
        CHECK(stop(0) == 0);
        CHECK(call(0, "first", 0) == -1);
        CHECK(call(1, "second", 0) == 200);         /* the other goes on */
        CHECK(start(0) && call(0, "first", 0) == 200);
        CHECK(stop(1) == 0 && call(0, "first", 0) == 200 && stop(0) == 0);
    }
    {
        mcp_profile p = mcp_profile_small;
        CHECK(mcp_loop_size(&p) > 0 && mcp_loop_size(&p) < 40000);
        p.out = 1000; CHECK(mcp_loop_size(&p) == 0);
        p = mcp_profile_small; p.workers = 9; CHECK(mcp_loop_size(&p) == 0);
        p = mcp_profile_small; p.nodes = 8; CHECK(mcp_loop_size(&p) == 0);
    }
    printf("two endpoints: sizes %lu and %lu, %d failures\n", (unsigned long)mcp_loop_size(&mcp_profile_default), (unsigned long)mcp_loop_size(&mcp_profile_small), bad);
    return bad != 0;
}
