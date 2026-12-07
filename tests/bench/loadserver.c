/* loadserver PORT WORKERS PROVIDERS - the real loop with some workers and many providers,
 * each in its own thread, on the test host. "sleep" is a plain tool; pN answers at once,
 * pN hangs when asked to ("hang":true). Measures the infrastructure, not AROS. */
#define _GNU_SOURCE
#include "../host/fixture.h"
#include "../../src/net/mcp_loop.h"
#include "../../src/core/mcp_host.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#define MAXP 128
static struct { mcp_session s; mcp_pcall c[2]; char buf[2][256]; mcp_tool t; mcp_node n[16]; char name[8]; pthread_mutex_t m; pthread_cond_t v; int wake; } P[MAXP];
static mcp_session *sessions[MAXP];
static int nprov;
static mcp_host host;
static mcp_account acc[2] = { { 1 << 20, 0, 1 << 20, 0, 0, 0, 0 }, { 1 << 20, 0, 1 << 20, 0, 0, 0, 0 } };
static mcp_ledger led = { 1 << 20, 1 << 20, 0, 0, acc, 2 };
static mcp_loop *loop;
static plat net;

static void pw(void *v)
{
    int i = (int)(long)v;
    pthread_mutex_lock(&P[i].m); P[i].wake = 1; pthread_cond_signal(&P[i].v); pthread_mutex_unlock(&P[i].m);
}
static void *provider(void *v)
{
    int i = (int)(long)v;
    mcp_pcall *c;
    for (;;) {
        pthread_mutex_lock(&P[i].m);
        while (!P[i].wake) pthread_cond_wait(&P[i].v, &P[i].m);
        P[i].wake = 0;
        pthread_mutex_unlock(&P[i].m);
        while ((c = mcp_prov_take(&P[i].s, 1)) != NULL)
            if (!memmem(c->buf, c->len, "hang", 4)) mcp_prov_answer(c, c->serial, c->len, 0);
    }
    return NULL;
}
static int fx_sleep(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int64_t ms = 0;
    (void)u; (void)err; (void)tok;
    mcp_json_int(a, mcp_json_get(a, n, "ms"), &ms);
    plat_sleep((long)ms);
    mcp_w_cstr(w, "slept");
    return 0;
}
static mcp_node sn[32];
static mcp_tool t_sleep = { "sleep", NULL, "Waits", "{\"type\":\"object\"}", sn, 32, 1, 1, fx_sleep, NULL, { 0, 0, 0 }, 0 };
static mcp_tool *table[4];
static mcp_server srv = { "load", "0", NULL, table, 4, 0, NULL, 0, NULL, 0 };
static int by_index(void *c, const mcp_session *s, const void *e) { (void)c; (void)e; return s == sessions[0]; }
static void ready(void *v)
{
    int i, ok = 0;
    uint32_t t = plat_ms(&net);
    (void)v;
    for (i = 0; i < nprov; i++) ok += mcp_host_open(&host, &P[i].s, NULL) == NULL;
    fprintf(stderr, "opened %d in %u ms\n", ok, plat_ms(&net) - t);
}
int main(int argc, char **argv)
{
    char h[32];
    const char *hosts[] = { h, NULL }, *err;
    int port = atoi(argv[1]), i, k;
    mcp_profile prof = mcp_profile_default;
    mcp_loop_config cfg = { 0x7F000001u, (uint16_t)port, { "/mcp", NULL, hosts, 0, NULL }, 3000, 5000, 3000, 0, 0 };
    void *mem;
    (void)argc;
    sprintf(h, "127.0.0.1:%d", port);
    nprov = atoi(argv[3]);
    prof.workers = atoi(argv[2]);
    if (getenv("OUT")) prof.out = (size_t)atoi(getenv("OUT"));
    mem = malloc(mcp_loop_size(&prof));
    if (mcp_server_add_tool(&srv, &t_sleep)) return 1;
    err = mcp_loop_init(mem, mcp_loop_size(&prof), &prof, &cfg, &srv, &loop);
    if (err) { fprintf(stderr, "%s\n", err); return 1; }
    for (i = 0; i < nprov; i++) {
        pthread_t t;
        mcp_tool tt = { P[i].name, NULL, "Answers", "{\"type\":\"object\"}", P[i].n, 16, 1, 1, NULL, NULL, { 0, 0, 0 }, 0 };
        sprintf(P[i].name, "p%d", i);
        P[i].t = tt;
        for (k = 0; k < 2; k++) { P[i].c[k].buf = P[i].buf[k]; P[i].c[k].cap = 256; }
        P[i].s.name = P[i].name; P[i].s.ledger = &led; P[i].s.block = 1024; P[i].s.calls = P[i].c; P[i].s.ncalls = 2; P[i].s.max_quarantine = 1; P[i].s.max_failures = 3;
        P[i].s.tools = &P[i].t; P[i].s.ntools = 1; P[i].s.wake = pw; P[i].s.wake_ctx = (void *)(long)i;
        pthread_mutex_init(&P[i].m, NULL); pthread_cond_init(&P[i].v, NULL);
        sessions[i] = &P[i].s;
        pthread_create(&t, NULL, provider, (void *)(long)i);
    }
    mcp_host_init(&host, &srv, sessions, nprov, &loop->pool);
    host.page = prof.out - MCP_LIST_HEAD;
    host.assign = by_index;
    if (!plat_init(&net)) return 1;
    return mcp_loop_run(loop, &net, ready, NULL);
}
