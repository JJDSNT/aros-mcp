/* Every call of the platform that can fail while a server starts is made to fail in turn.
 * The server must say so, leave nothing behind and start again afterwards. Links with
 * --wrap; the loop allocates nothing itself. */
#define _GNU_SOURCE
#include "../../src/net/mcp_loop.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/socket.h>

static int countdown = -1, hit;
static int fail(void) { if (countdown >= 0 && countdown-- == 0) { hit = 1; errno = ENOMEM; return 1; } return 0; }
#define W(ret, name, proto, args) ret __real_##name proto; ret __wrap_##name proto; ret __wrap_##name proto { return fail() ? -1 : __real_##name args; }
W(int, socket, (int a, int b, int c), (a, b, c))
W(int, bind, (int a, const struct sockaddr *b, socklen_t c), (a, b, c))
W(int, listen, (int a, int b), (a, b))
W(int, pipe, (int *a), (a))
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *v) { return fail() ? EAGAIN : __real_pthread_create(t, a, f, v); }

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "x");
    return 0;
}
static mcp_node sn[8];
static mcp_tool tool = { "hello", NULL, "x", "{\"type\":\"object\"}", sn, 8, 1, 1, hello, NULL, { 0, 0, 0 }, 0 };
static mcp_tool *table[1];
static mcp_server srv = { "s", "0", NULL, table, 1, 0, NULL, 0, NULL, 0 };
static plat net;
static void ready(void *v) { (void)v; plat_stop(&net); }
static int fds(void) { DIR *d = opendir("/proc/self/fd"); int n = 0; while (readdir(d)) n++; closedir(d); return n; }

/* 0 ran and ended, 1 refused, -1 wrong */
static int once(int workers, int port)
{
    static const char *hosts[] = { "127.0.0.1", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 0, { "/mcp", NULL, hosts, 0, NULL }, 1000, 1000, 1000, 0, 0, NULL, 0, 0, 0 };
    mcp_profile p = mcp_profile_default;
    mcp_loop *l;
    void *m;
    int rc;
    cfg.port = (uint16_t)port;
    p.workers = workers;
    if (!plat_init(&net)) return 1;
    m = malloc(mcp_loop_size(&p));
    if (mcp_loop_init(m, mcp_loop_size(&p), &p, &cfg, &srv, &l)) return -1;
    rc = mcp_loop_run(l, &net, ready, NULL);
    plat_done(&net);
    free(m);
    return rc == 0 ? 0 : rc == -1 ? 1 : -1;
}

int main(void)
{
    int w, k, bad = 0, points = 0, before;
    if (mcp_server_add_tool(&srv, &tool)) return 1;
    for (w = 1; w <= PLAT_MAX_WORKERS; w++) {
        if (once(w, 18871)) bad++;
        before = fds();
        for (k = 0; ; k++) {
            int rc;
            countdown = k;
            hit = 0;
            rc = once(w, 18871);
            countdown = -1;
            if (!hit) { if (rc) bad++; break; }
            points++;
            if (rc != 1) { printf("workers %d, failure %d: rc %d\n", w, k, rc); bad++; }
            if (fds() != before) { printf("workers %d, failure %d: descriptors left\n", w, k); bad++; before = fds(); }
            if (once(w, 18871)) { printf("workers %d, failure %d: does not start again\n", w, k); bad++; }
        }
    }
    printf("start: %d failure points, %d failures\n", points, bad);
    return bad != 0;
}
