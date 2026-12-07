/* Deadlines when the millisecond counter comes round, and when a reading is a second off
 * for a moment (as GetUpTime() on amiga-m68k was before AROS #2305). Real time is the
 * judge. Links with --wrap=plat_ms. */
#define _GNU_SOURCE
#include "../../src/net/mcp_loop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

static uint32_t shift;                  /* atomic */
static int glitch;                      /* every n-th reading is off by this many ms */
static unsigned reading;
uint32_t __real_plat_ms(plat *);
uint32_t __wrap_plat_ms(plat *);
uint32_t __wrap_plat_ms(plat *p)
{
    unsigned n = __atomic_add_fetch(&reading, 1, __ATOMIC_RELAXED);
    uint32_t t = __real_plat_ms(p) + __atomic_load_n(&shift, __ATOMIC_RELAXED);
    return n % 7 == 3 ? t + (uint32_t)__atomic_load_n(&glitch, __ATOMIC_RELAXED) : t;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

static int slow(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    int i;
    (void)u; (void)a; (void)n; (void)e;
    for (i = 0; i < 80 && !t->cancelled(t->ctx); i++) plat_sleep(50);
    mcp_w_cstr(w, "x");
    return 0;
}
/* Says how long its caller still waits. One worker: what the queue took must be gone. */
static int left(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)a; (void)n; (void)e;
    mcp_w_obj(w); mcp_w_key(w, "left"); mcp_w_int(w, (int64_t)t->left_ms); mcp_w_obj_end(w);
    return 0;
}
static int hold(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    plat_sleep(400);
    mcp_w_cstr(w, "x");
    return 0;
}
static mcp_node ln[2][8];
static mcp_tool tleft = { "left", NULL, "x", "{\"type\":\"object\"}", ln[0], 8, 1, 1, left, NULL, { 0, 0, 0 }, 0 };
static mcp_tool thold = { "hold", NULL, "x", "{\"type\":\"object\"}", ln[1], 8, 1, 1, hold, NULL, { 0, 0, 0 }, 0 };
static mcp_node sn[8];
static mcp_tool tool = { "slow", NULL, "x", "{\"type\":\"object\"}", sn, 8, 1, 1, slow, NULL, { 0, 0, 0 }, 0 };
static mcp_tool *table[3];
static mcp_server srv = { "s", "0", NULL, table, 3, 0, NULL, 0, NULL, 0 };
static plat net;
static int up;
static void request(char *req, const char *name)
{
    char body[300];
    sprintf(body, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{},\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}", name);
    sprintf(req, "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\nMCP-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: %s\r\nContent-Length: %d\r\n\r\n%s", name, (int)strlen(body), body);
}
static void *holder(void *v) { char req[1200]; (void)v; request(req, "hold");
    { struct sockaddr_in a; char b[600]; int fd = socket(AF_INET, SOCK_STREAM, 0); memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(18873); a.sin_addr.s_addr = htonl(0x7F000001u);
      if (!connect(fd, (struct sockaddr *)&a, sizeof a) && send(fd, req, strlen(req), 0) > 0 && recv(fd, b, sizeof b, 0) < 0) perror("recv");
      close(fd); } return NULL; }
static void ready(void *v) { (void)v; __atomic_store_n(&up, 1, __ATOMIC_RELEASE); }
static void *server(void *v) { mcp_loop_run(v, &net, ready, NULL); return NULL; }

static char last[600];
static double ask(const char *s)
{
    struct sockaddr_in a;
    struct timeval tv = { 6, 0 };
    char *b = last;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    double t = now();
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(18873); a.sin_addr.s_addr = htonl(0x7F000001u);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
    if (*s && send(fd, s, strlen(s), 0) < 0) return -1;
    {   /* the first bytes time the answer; the rest, to the server's close, complete it: the head
         * and the body may come in separate segments (a single recv saw only the head) */
        size_t got = 0;
        ssize_t k = recv(fd, b, sizeof last - 1, 0);
        if (k <= 0) { close(fd); return 99; }
        t = now() - t;
        got = (size_t)k;
        while (got < sizeof last - 1 && (k = recv(fd, b + got, sizeof last - 1 - got, 0)) > 0) got += (size_t)k;
        b[got] = 0;
    }
    close(fd);
    return t;
}

int main(void)
{
    static const char *hosts[] = { "127.0.0.1", NULL };
    /* what is on, and how early and how late a limit of 1 s may then be */
    static const struct { const char *name; uint32_t wrap_in; int glitch; double lo, hi; } c[] = {
        { "plain", 0, 0, .95, 1.3 }, { "wraps at once", 10, 0, .95, 1.3 }, { "wraps in the wait", 500, 0, .95, 1.3 }, { "wraps at the limit", 1000, 0, .95, 1.3 },
        { "sign bit in the wait", 500, -1, .95, 1.3 }, { "a second ahead at times", 0, 1000, 0, 2.3 }, { "a second back at times", 0, -1000, .0, 2.3 },
    };
    mcp_loop_config cfg = { 0x7F000001u, 18873, { "/mcp", NULL, hosts, 0, NULL }, 1000, 1000, 1000, 0, 0, NULL, 0, 0, 0 };
    char req[1200];
    int k, bad = 0, n = 0;
    if (mcp_server_add_tool(&srv, &tool) || mcp_server_add_tool(&srv, &tleft) || mcp_server_add_tool(&srv, &thold)) return 1;
    request(req, "slow");
    for (k = 0; k < (int)(sizeof c / sizeof *c); k++) {
        void *m = malloc(mcp_loop_size(&mcp_profile_default));
        mcp_loop *l;
        pthread_t t;
        int q;
        up = 0;
        if (!plat_init(&net) || mcp_loop_init(m, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &l)) return 1;
        pthread_create(&t, NULL, server, l);
        while (!__atomic_load_n(&up, __ATOMIC_ACQUIRE)) plat_sleep(5);
        for (q = 0; q < 2; q++) {                       /* the read limit, the run limit */
            double took;
            uint32_t edge = c[k].glitch == -1 ? 0x80000000u : 0;
            __atomic_store_n(&shift, c[k].wrap_in ? edge - __real_plat_ms(&net) - c[k].wrap_in : 0, __ATOMIC_RELAXED);
            __atomic_store_n(&glitch, c[k].glitch == -1 ? 0 : c[k].glitch, __ATOMIC_RELAXED);
            took = ask(q ? req : "");
            n++;
            if (took < c[k].lo || took > c[k].hi) { printf("%s, %s: %.2f s\n", c[k].name, q ? "run" : "read", took); bad++; }
            __atomic_store_n(&glitch, 0, __ATOMIC_RELAXED);
        }
        __atomic_store_n(&shift, 0, __ATOMIC_RELAXED);
        plat_stop(&net);
        pthread_join(t, NULL);
        plat_done(&net);
        free(m);
    }
    {   /* what a tool is told */
        void *m;
        mcp_profile p = mcp_profile_default;
        mcp_loop *l;
        pthread_t t, h;
        char *at;
        long got[2] = { -1, -1 };
        p.workers = 1;
        m = malloc(mcp_loop_size(&p));
        up = 0;
        if (!plat_init(&net) || mcp_loop_init(m, mcp_loop_size(&p), &p, &cfg, &srv, &l)) return 1;
        pthread_create(&t, NULL, server, l);
        while (!__atomic_load_n(&up, __ATOMIC_ACQUIRE)) plat_sleep(5);
        request(req, "left");
        ask(req);
        if ((at = strstr(last, "\"left\":")) != NULL) got[0] = atol(at + 7);
        pthread_create(&h, NULL, holder, NULL);
        plat_sleep(100);                /* it holds the worker 300 ms more */
        ask(req);
        if ((at = strstr(last, "\"left\":")) != NULL) got[1] = atol(at + 7);
        pthread_join(h, NULL);
        n += 2;
        if (got[0] < 900 || got[0] > 1000) { printf("left at once: %ld\n", got[0]); bad++; }
        if (got[1] < 500 || got[1] > 800) { printf("left after the queue: %ld (answer: %.300s)\n", got[1], last); bad++; }
        plat_stop(&net);
        pthread_join(t, NULL);
        plat_done(&net);
        free(m);
    }
    printf("clock: %d limits, %d failures\n", n, bad);
    return bad != 0;
}
