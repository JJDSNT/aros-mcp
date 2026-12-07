/* test_hub - mcp_hub against real servers (build/posix_server, one process each): several servers
 * at once, each listed, called, refused, stopped or recovered on its own (ISSUE-0024 O9).
 *
 *   test_hub POSIX_SERVER
 *
 * Built with ASan and UBSan (test_hub) and with TSAN (test_hub_tsan). */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "../../src/net/mcp_hub.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)

static const char *server_bin;
static int base;
static char tokfile[64];

/* ---- the servers ---- */

static pid_t start_server(int port, const char *token_file)
{
    pid_t pid = fork();
    if (pid == 0) {
        char p[16];
        int fd = open("/dev/null", 1);
        if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }     /* never the test's pipe */
        snprintf(p, sizeof p, "%d", port);
        if (token_file) { setenv("TOKEN_FILE", token_file, 1); setenv("PLAIN_AUTH", "1", 1); }
        execl(server_bin, server_bin, p, "60000", (char *)NULL);
        _exit(127);
    }
    for (int i = 0; i < 100; i++) {         /* up when it accepts */
        int s = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons((uint16_t)port);
        a.sin_addr.s_addr = htonl(0x7F000001u);
        if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) { close(s); return pid; }
        close(s);
        usleep(50000);
    }
    return pid;
}

static void stop_server(pid_t pid)
{
    if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
}

/* ---- events ---- */

#define EVS 256
static struct { int kind, server, state, outcome, effect, kind_of, ntools; unsigned gen; long user; char name[32], text[200], answer[200]; } ev[EVS];
static int nev;

static void on_event(void *ctx, const mcp_hub_event *e)
{
    (void)ctx;
    if (nev >= EVS) return;
    ev[nev].kind = e->kind;
    ev[nev].server = e->server;
    ev[nev].state = e->state;
    ev[nev].outcome = e->outcome;
    ev[nev].effect = e->effect;
    ev[nev].kind_of = e->kind_of;
    ev[nev].ntools = e->ntools;
    ev[nev].gen = e->gen;
    ev[nev].user = (long)(intptr_t)e->user;
    snprintf(ev[nev].name, sizeof ev[nev].name, "%s", e->name ? e->name : "");
    snprintf(ev[nev].text, sizeof ev[nev].text, "%s", e->text ? e->text : "");
    snprintf(ev[nev].answer, sizeof ev[nev].answer, "%.*s", (int)(e->len < 199 ? e->len : 199), e->answer ? e->answer : "");
    nev++;
}

static int done_of(long user)
{
    for (int i = 0; i < nev; i++) if (ev[i].kind == MCP_HUB_EV_DONE && ev[i].user == user) return i;
    return -1;
}

static int state_of(mcp_hub *h, int id)
{
    mcp_hub_info in;
    return mcp_hub_info_of(h, id, &in) ? -1 : in.state;
}

static plat net;
static mcp_hub *hub;

/* Serves the hub until pred holds or ms pass; 1 when it held. */
static int run_until(int (*pred)(void *), void *arg, long ms)
{
    uint32_t end = plat_ms(&net) + (uint32_t)ms;
    for (;;) {
        fd_set r, w;
        long wait = mcp_hub_service(hub);
        int32_t left;
        if (pred && pred(arg)) return 1;
        left = (int32_t)(end - plat_ms(&net));
        if (left <= 0) return 0;
        if (wait < 0 || wait > left) wait = left;
        if (wait > 100) wait = 100;
        FD_ZERO(&r);
        FD_ZERO(&w);
        plat_select(&net, 0, &r, &w, wait);
    }
}
static int p_state_id, p_state;
static int pred_state(void *a) { (void)a; return state_of(hub, p_state_id) == p_state; }
static int wait_state(int id, int st, long ms) { p_state_id = id; p_state = st; return run_until(pred_state, NULL, ms); }
static int pred_done(void *a) { return done_of((long)(intptr_t)a) >= 0; }
static int wait_done(long user, long ms) { return run_until(pred_done, (void *)(intptr_t)user, ms) ? done_of(user) : -1; }
static int pred_removed(void *a)
{
    for (int i = 0; i < nev; i++) if (ev[i].kind == MCP_HUB_EV_REMOVED && !strcmp(ev[i].name, (const char *)a)) return 1;
    return 0;
}

static int add(const char *name, int port, const char *token, int lab, int callers)
{
    mcp_hub_server s;
    const char *why = NULL;
    int id;
    memset(&s, 0, sizeof s);
    s.name = name;
    s.ip = 0x7F000001u;
    s.port = (uint16_t)port;
    s.token = token;
    s.lab = lab;
    s.callers = callers;
    s.timeout_ms = 15000;
    id = mcp_hub_add(hub, &s, &why);
    if (id < 0) printf("note: add %s: %s\n", name, why ? why : "?");
    return id;
}

int main(int argc, char **argv)
{
    static char mem[1 << 20];
    pid_t pa, pb, pd;
    int a, b, c, d, e, k, i, why;
    size_t base_bytes;
    const char *w;
    FILE *f;
    if (argc < 2) { fprintf(stderr, "test_hub POSIX_SERVER\n"); return 2; }
    server_bin = argv[1];
    signal(SIGPIPE, SIG_IGN);
    base = 21000 + (int)(getpid() % 4000) * 2;
    if (base + 8 > 65000) base = 21000;
    snprintf(tokfile, sizeof tokfile, "build/test_hub.%d.token", (int)getpid());
    if (!(f = fopen(tokfile, "w"))) return 2;
    fputs("hub-right-token-1\n", f);
    fclose(f);

    pa = start_server(base, NULL);                  /* A: open */
    pb = start_server(base + 1, tokfile);           /* B and C: the same server, a token (a lab) */
    CHECK(plat_init(&net), "plat");
    CHECK(mcp_hub_size() <= sizeof mem, "size");
    w = mcp_hub_init(mem, sizeof mem, &net, 9, 4, on_event, NULL, &hub);
    CHECK(w && !hub, "more than 8 servers refused");
    w = mcp_hub_init(mem, sizeof mem, &net, 4, 4, on_event, NULL, &hub);
    CHECK(!w && hub, "init: %s", w ? w : "");
    base_bytes = mcp_hub_bytes(hub);

    /* configuration refused before anything is made */
    CHECK(add("bad name", base, NULL, 0, 1) < 0, "a bad name refused");
    CHECK(add("plaintok", base + 1, "hub-right-token-1", 0, 1) < 0, "a token without TLS outside a lab refused");
    CHECK(add("big", base, NULL, 0, 3) < 0, "more than 2 callers refused");

    a = add("A", base, NULL, 0, 1);
    b = add("B", base + 1, "hub-right-token-1", 1, 2);
    c = add("C", base + 1, "hub-wrong-token-1", 1, 1);
    d = add("D", base + 2, NULL, 0, 1);             /* nothing there yet */
    CHECK(a >= 0 && b >= 0 && c >= 0 && d >= 0, "four servers added");
    CHECK(add("A", base, NULL, 0, 1) < 0, "a name twice refused");
    CHECK(add("E", base, NULL, 0, 1) < 0, "the program's bound (4) refused a fifth");

    CHECK(wait_state(a, MCP_HUB_S_READY, 10000), "A ready");
    CHECK(wait_state(b, MCP_HUB_S_READY, 10000), "B ready with its token");
    CHECK(wait_state(c, MCP_HUB_S_STOPPED, 10000), "C stopped: its token refused");
    CHECK(wait_state(d, MCP_HUB_S_BACKOFF, 10000), "D backing off: unreachable");
    {
        mcp_hub_info in;
        const char *cat;
        size_t n;
        mcp_hub_info_of(hub, c, &in);
        CHECK(strstr(in.why, "401") && strstr(in.why, "not retried"), "C's reason: %s", in.why);
        CHECK(!strstr(in.why, "token-") , "no token in a reason");
        mcp_hub_info_of(hub, a, &in);
        CHECK(in.ntools > 5 && in.gen == 1, "A's catalog: %d tools, gen %u", in.ntools, in.gen);
        CHECK(!mcp_hub_catalog(hub, a, &cat, &n) && strstr(cat, "\"echo\""), "A's catalog holds echo");
        CHECK(mcp_hub_catalog(hub, d, &cat, &n) < 0, "D has no catalog");
    }
    k = nev;
    run_until(NULL, NULL, 1500);
    {
        int again = 0;
        for (i = k; i < nev; i++) again += ev[i].server == c && ev[i].kind == MCP_HUB_EV_STATE;
        CHECK(!again, "C not retried (%d state changes)", again);
    }

    /* calls: answers, refusals, bounds */
    CHECK(mcp_hub_call(hub, a, "echo", "{\"n\":1}", (void *)1, &why) >= 0, "A echo queued");
    CHECK(mcp_hub_call(hub, b, "echo", "{\"n\":2}", (void *)2, &why) >= 0, "B echo queued");
    CHECK((k = wait_done(1, 10000)) >= 0 && ev[k].outcome == MCP_HUB_R_OK && ev[k].effect == MCP_HUB_F_DONE &&
          ev[k].kind_of == MCP_HUB_K_RESULT && !strstr(ev[k].answer, "isError\":true"), "A echo answered: %s", k >= 0 ? ev[k].answer : "-");
    CHECK((k = wait_done(2, 10000)) >= 0 && ev[k].outcome == MCP_HUB_R_OK && !strstr(ev[k].answer, "isError\":true"), "B echo answered (its token)");
    CHECK(mcp_hub_call(hub, c, "echo", "{}", (void *)3, &why) < 0 && why == MCP_HUB_Q_NOTREADY, "C refuses calls: stopped");
    CHECK(mcp_hub_call(hub, d, "echo", "{}", (void *)3, &why) < 0 && why == MCP_HUB_Q_NOTREADY, "D refuses calls: not ready");
    CHECK(mcp_hub_call(hub, 7, "echo", "{}", (void *)3, &why) < 0 && why == MCP_HUB_Q_NOSERVER, "no such server");

    /* isolation: A (one caller) held by a long call; B still answers at once */
    CHECK(mcp_hub_call(hub, a, "sleep", "{\"ms\":3000}", (void *)10, &why) >= 0, "A sleep 3 s");
    run_until(NULL, NULL, 200);
    {
        uint32_t t0 = plat_ms(&net);
        CHECK(mcp_hub_call(hub, b, "echo", "{\"n\":3}", (void *)11, &why) >= 0, "B echo while A sleeps");
        CHECK((k = wait_done(11, 5000)) >= 0 && ev[k].outcome == MCP_HUB_R_OK, "B answered");
        CHECK(plat_ms(&net) - t0 < 1500 && done_of(10) < 0, "B answered in %u ms while A still slept", (unsigned)(plat_ms(&net) - t0));
    }
    /* A's queue: its caller busy, a second call waits; cancelled while queued: effect none */
    CHECK((k = mcp_hub_call(hub, a, "echo", "{\"n\":4}", (void *)12, &why)) >= 0, "A echo queued behind the sleep");
    CHECK(mcp_hub_cancel(hub, k) == 1, "cancel taken");
    CHECK((k = wait_done(12, 2000)) >= 0 && ev[k].outcome == MCP_HUB_R_CANCELLED && ev[k].effect == MCP_HUB_F_NONE,
          "queued call cancelled, effect none");
    /* per-server bound: A holds the sleep; 3 more fit, the fifth is busy */
    for (i = 0; i < 3; i++) CHECK(mcp_hub_call(hub, a, "echo", "{\"n\":5}", (void *)(intptr_t)(20 + i), &why) >= 0, "A queue %d", i);
    CHECK(mcp_hub_call(hub, a, "echo", "{\"n\":5}", (void *)30, &why) < 0 && why == MCP_HUB_Q_BUSY, "A's fifth request: busy");
    CHECK((k = wait_done(10, 8000)) >= 0 && ev[k].outcome == MCP_HUB_R_OK && strstr(ev[k].answer, "slept"), "A sleep answered");
    for (i = 0; i < 3; i++) CHECK(wait_done(20 + i, 5000) >= 0, "A queued %d answered", i);

    /* a running call cancelled: the socket closed, effect unknown */
    CHECK((k = mcp_hub_call(hub, a, "sleep", "{\"ms\":5000}", (void *)40, &why)) >= 0, "A sleep 5 s");
    run_until(NULL, NULL, 300);
    CHECK(mcp_hub_cancel(hub, k) == 1, "cancel of a running call");
    CHECK((k = wait_done(40, 3000)) >= 0 && ev[k].outcome == MCP_HUB_R_CANCELLED && ev[k].effect == MCP_HUB_F_UNKNOWN,
          "running call cancelled, effect unknown (outcome %s)", k >= 0 ? mcp_hub_outcome_name(ev[k].outcome) : "-");

    /* recovery: D's server appears: listed on the next backoff */
    pd = start_server(base + 2, NULL);
    CHECK(wait_state(d, MCP_HUB_S_READY, 15000), "D ready once its server came");
    /* A's server dies: the next call finds it gone, A backs off, the others are untouched */
    stop_server(pa);
    CHECK(mcp_hub_call(hub, a, "echo", "{\"n\":5}", (void *)50, &why) >= 0, "A echo after its server died");
    CHECK((k = wait_done(50, 5000)) >= 0 && ev[k].outcome == MCP_HUB_R_CONNECT && ev[k].effect == MCP_HUB_F_NONE,
          "A: connect, effect none");
    CHECK(state_of(hub, a) == MCP_HUB_S_BACKOFF, "A backing off");
    CHECK(state_of(hub, b) == MCP_HUB_S_READY && state_of(hub, d) == MCP_HUB_S_READY, "B and D still ready");
    pa = start_server(base, NULL);
    CHECK(wait_state(a, MCP_HUB_S_READY, 15000), "A ready again");
    {
        mcp_hub_info in;
        mcp_hub_info_of(hub, a, &in);
        CHECK(in.gen == 2, "A's catalog: a new generation (%u)", in.gen);
    }
    /* enable C again: still the wrong token, stopped again, once */
    CHECK(mcp_hub_enable(hub, c, 1) == 0 && wait_state(c, MCP_HUB_S_STOPPED, 10000), "C enabled, refused again");
    /* disable B: its calls cancelled, refused */
    CHECK(mcp_hub_call(hub, b, "sleep", "{\"ms\":3000}", (void *)60, &why) >= 0, "B sleep");
    run_until(NULL, NULL, 200);
    CHECK(mcp_hub_enable(hub, b, 0) == 0, "B disabled");
    CHECK((k = wait_done(60, 3000)) >= 0 && ev[k].outcome == MCP_HUB_R_CANCELLED, "B's call cancelled by the disable");
    CHECK(mcp_hub_call(hub, b, "echo", "{}", (void *)61, &why) < 0 && why == MCP_HUB_Q_NOTREADY, "B refuses: disabled");
    /* remove C and B: gone, room again */
    CHECK(mcp_hub_remove(hub, c) == 0 && mcp_hub_remove(hub, b) == 0, "removed");
    CHECK(run_until(pred_removed, (void *)"C", 3000) && run_until(pred_removed, (void *)"B", 3000), "REMOVED events");
    CHECK(mcp_hub_find(hub, "B") < 0 && mcp_hub_find(hub, "C") < 0, "B and C gone");
    e = add("E", base + 1, "hub-right-token-1", 1, 1);
    CHECK(e >= 0 && wait_state(e, MCP_HUB_S_READY, 10000), "E added in the room freed, ready");

    /* stop with a call running: it ends, its event comes, everything is given back */
    CHECK(mcp_hub_call(hub, d, "sleep", "{\"ms\":4000}", (void *)70, &why) >= 0, "D sleep");
    run_until(NULL, NULL, 200);
    {
        uint32_t t0 = plat_ms(&net);
        mcp_hub_stop(hub);
        k = done_of(70);
        CHECK(k >= 0 && ev[k].outcome == MCP_HUB_R_CANCELLED, "stop cancelled D's call");
        CHECK(plat_ms(&net) - t0 < 3000, "stop took %u ms", (unsigned)(plat_ms(&net) - t0));
    }
    CHECK(mcp_hub_bytes(hub) <= base_bytes, "every block given back (%lu, at start %lu)",
          (unsigned long)mcp_hub_bytes(hub), (unsigned long)base_bytes);
    plat_done(&net);
    stop_server(pa);
    stop_server(pb);
    stop_server(pd);
    remove(tokfile);
    printf("test_hub: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
