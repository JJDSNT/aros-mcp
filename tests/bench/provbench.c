/* provbench [calls] - what the provider contract costs, same source everywhere.
 *   S   plain callback, mcp_server_handle() in this task
 *   S+  the same in a server that also has a session directory (tool still plain)
 *   W   plain callback through the pool and a worker
 *   C   deferred: worker, provider task, worker
 * PLAIN: without the provider module, to compare program size. */
#include "../../src/net/plat.h"
#ifndef PLAIN
#include "../../src/core/mcp_host.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __AROS__
#include <proto/exec.h>
#include <proto/dos.h>
#include <devices/timer.h>
#include <proto/timer.h>
struct Device *TimerBase;
static struct timerequest tr;
static unsigned long long us(void) { struct timeval t; GetSysTime(&t); return (unsigned long long)t.tv_secs * 1000000 + t.tv_micro; }
#else
#include <time.h>
static unsigned long long us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000 + (unsigned long long)t.tv_nsec / 1000; }
#endif

#define META "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}"
#define CALL(n) "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{" META ",\"name\":\"" n "\",\"arguments\":{\"a\":1}}}"

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "hello");
    return 0;
}
static mcp_node sn[16];
static mcp_tool tool = { "hello", NULL, "x", "{\"type\":\"object\"}", sn, 16, 1, 1, hello, NULL, { 0, 0, 0 }, 0 };
static mcp_tool *table[1];
static mcp_node nodes[2][128];
static mcp_server srv = { "b", "0", NULL, table, 1, 0, nodes[0], 128, NULL, 0 };
static mcp_server wsrv;
static mcp_pool pool;
static plat net;
static mcp_req reqs[2];
static char out[2048];
static size_t olen;
static const char *body;
static int status;
static mcp_span idspan;

/* Stack of a task below its first function: painted, then looked at. */
#define PAINT 6000
static long used[2];
static char *painted[2];
static void __attribute__((noinline)) paint(int i)
{
    volatile char a[PAINT];
    size_t k;
    for (k = 0; k < PAINT; k++) a[k] = (char)0xA5;
    painted[i] = (char *)a;
}
static void __attribute__((noinline)) look(int i)
{
    size_t k;
    for (k = 0; k < PAINT && painted[i][k] == (char)0xA5; k++) ;
    used[i] = (long)(PAINT - k);
}

static void got_id(void *c, mcp_span id) { (void)c; idspan = id; }

static void __attribute__((noinline)) serve(mcp_req *r)
{
    mcp_token tok;
    int st;
    memset(&tok, 0, sizeof tok);
    tok.cancelled = mcp_req_cancelled;
    tok.id = got_id;
    tok.req = r;
    tok.ctx = r;
#ifndef PLAIN
    if (r->call) st = wsrv.dir->complete(&wsrv, r, idspan, out, sizeof out, &olen);
    else
#endif
        st = mcp_server_handle(&wsrv, NULL, &tok, body, strlen(body), out, sizeof out, &olen);
    if (st == MCP_DEFERRED) return;
    status = st;
    mcp_req_finish(r);
    mcp_req_release(r);
}

#ifndef PLAIN
static mcp_tool ptool = { "p_hello", NULL, "x", "{\"type\":\"object\"}", NULL, 16, 1, 1, NULL, NULL, { 0, 0, 0 }, 0 };
static mcp_node pn[16];
static mcp_session sess;
static mcp_session *sessions[1] = { &sess };
static mcp_pcall calls[2];
static char cbuf[2][256];
static mcp_host host;
static mcp_account accounts[1] = { { 4096, 0, 4096, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 4096, 4096, 0, 0, accounts, 1 };
static void __attribute__((noinline)) provide(void)
{
    mcp_pcall *c;
    while ((c = mcp_prov_take(&sess, 1)) != NULL) {
        memcpy(c->buf, "\"hello\"", 7);
        mcp_prov_answer(c, c->serial, 7, 0);
    }
}
#endif

static void task(void *arg, int index)
{
    (void)arg;
    paint(index);
    for (;;) {
        mcp_req *r;
#ifndef PLAIN
        if (index == 1) { provide(); look(1); if (mcp_pool_stopping(&pool)) return; plat_worker_wait(&net, 1); continue; }
#endif
        r = index == 0 ? mcp_pool_take(&pool) : NULL;
        if (r) { serve(r); look(0); continue; }
        if (mcp_pool_stopping(&pool)) return;
        plat_worker_wait(&net, index);
    }
}

static void through(const char *what, const char *b, int n)
{
    unsigned long long t = us();
    int i, bad = 0;
    body = b;
    for (i = 0; i < n; i++) {
        mcp_req *r = mcp_pool_create(&pool);
        mcp_req_submit(r);
        while (mcp_req_outcome(r) == MCP_O_NONE) {
            fd_set a, w;
            FD_ZERO(&a);
            FD_ZERO(&w);
            plat_select(&net, 0, &a, &w, 2000);
        }
        if (mcp_req_outcome(r) != MCP_O_DONE || status != 200 || !strstr(out, "hello")) bad++;
        mcp_req_release(r);
    }
    t = us() - t;
    printf("%-3s %8.1f us/call, worker stack %ld, provider stack %ld%s\n", what, (double)t / n, used[0], used[1], bad ? " BAD" : "");
}

static void direct(const char *what, int n)
{
    unsigned long long t = us();
    int i;
    n *= 20;            /* the clock may step by milliseconds */
    for (i = 0; i < n; i++) mcp_server_handle(&srv, NULL, NULL, CALL("hello"), sizeof CALL("hello") - 1, out, sizeof out, &olen);
    t = us() - t;
    printf("%-3s %8.1f us/call\n", what, (double)t / n);
}

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 1000;
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef __AROS__
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
#endif
    if (mcp_server_add_tool(&srv, &tool) || !plat_init(&net)) { printf("no start\n"); return 20; }
    mcp_pool_init(&pool, &net.ops, reqs, 2);
    direct("S", n);
    wsrv = srv;
    wsrv.nodes = nodes[1];
#ifndef PLAIN
    ptool.schema_nodes = pn;
    calls[0].buf = cbuf[0]; calls[1].buf = cbuf[1];
    calls[0].cap = calls[1].cap = sizeof cbuf[0];
    sess.name = "b"; sess.ledger = &ledger; sess.block = 1000; sess.calls = calls; sess.ncalls = 2; sess.max_quarantine = 1; sess.max_failures = 2;
    sess.tools = &ptool; sess.ntools = 1;
    sess.wake = net.ops.wake_workers;
    sess.wake_ctx = &net;
    mcp_host_init(&host, &srv, sessions, 1, &pool);
    wsrv.dir = srv.dir;
    if (mcp_host_open(&host, &sess, NULL)) { printf("no session\n"); return 20; }
    direct("S+", n);
    printf("sizes: session %lu, call slot %lu, host %lu, req %lu, tool %lu, pool %lu, server %lu\n", (unsigned long)sizeof(mcp_session), (unsigned long)sizeof(mcp_pcall),
           (unsigned long)sizeof(mcp_host), (unsigned long)sizeof(mcp_req), (unsigned long)sizeof(mcp_tool), (unsigned long)sizeof(mcp_pool), (unsigned long)sizeof(mcp_server));
#endif
    plat_workers_start(&net, 2, 16384, task, NULL);
    through("W", CALL("hello"), n);
#ifndef PLAIN
    through("C", CALL("p_hello"), n);
#endif
    mcp_pool_stop(&pool);
    plat_workers_join(&net);
#ifndef PLAIN
    printf("close %d idle %d pool idle %d\n", mcp_prov_close(&sess, 1), 1, mcp_pool_idle(&pool));
#endif
    plat_done(&net);
    return 0;
}
