/* Test host platform. */
#define _GNU_SOURCE
#include "plat.h"
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>

static volatile sig_atomic_t broke;     /* Ctrl-C is the process's, as on AROS the task's */

static void on_signal(int s) { (void)s; broke = 1; }
static void lock(void *c) { pthread_mutex_lock(&((plat *)c)->mu); }
static void unlock(void *c) { pthread_mutex_unlock(&((plat *)c)->mu); }
static void wake_workers(void *c)
{
    plat *p = c;
    pthread_mutex_lock(&p->wm);
    for (int i = 0; i < PLAT_MAX_WORKERS; i++) p->flags[i] = 1;
    pthread_cond_broadcast(&p->wc);
    pthread_mutex_unlock(&p->wm);
}
static void wake_owner(void *c) { if (write(((plat *)c)->fds[1], "x", 1) < 0) {} }

static int nonblock(int fd) { return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }

int plat_init(plat *p)
{
    struct sigaction sa;
    memset(p, 0, sizeof *p);
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (pipe(p->fds)) return 0;
    nonblock(p->fds[0]);
    nonblock(p->fds[1]);
    pthread_mutex_init(&p->mu, NULL);
    pthread_mutex_init(&p->wm, NULL);
    pthread_cond_init(&p->wc, NULL);
    p->ops.lock = lock;
    p->ops.unlock = unlock;
    p->ops.wake_workers = wake_workers;
    p->ops.wake_owner = wake_owner;
    p->ops.ctx = p;
    return 1;
}

void plat_done(plat *p) { close(p->fds[0]); close(p->fds[1]); }

void plat_stop(plat *p)
{
    __atomic_store_n(&p->stop, 1, __ATOMIC_RELEASE);
    wake_owner(p);
}

static void *entry(void *v)
{
    plat *p = *(plat **)v;
    for (int i = 0; i < PLAT_MAX_WORKERS; i++)
        if ((void *)&p->wk[i] == v) p->fn(p->arg, p->wk[i].i);
    return NULL;
}

int plat_workers_start(plat *p, int n, unsigned long stack, void (*fn)(void *, int), void *arg)
{
    (void)stack;
    p->fn = fn;
    p->arg = arg;
    for (p->started = 0; p->started < n; p->started++) {
        p->wk[p->started].p = p;
        p->wk[p->started].i = p->started;
        if (pthread_create(&p->threads[p->started], NULL, entry, &p->wk[p->started])) return 0;
    }
    return 1;
}

void plat_worker_wait(plat *p, int i)
{
    pthread_mutex_lock(&p->wm);
    while (!p->flags[i]) pthread_cond_wait(&p->wc, &p->wm);
    p->flags[i] = 0;
    pthread_mutex_unlock(&p->wm);
}

void plat_workers_join(plat *p) { while (p->started) pthread_join(p->threads[--p->started], NULL); }

uint32_t plat_ms(plat *p)
{
    (void)p;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

void plat_sleep(int ms) { usleep((useconds_t)ms * 1000); }

void plat_set_tick(plat *p, unsigned long mask, long (*fn)(void *), void *arg)
{
    (void)mask;
    p->tick = fn;
    p->tick_arg = arg;
}

int plat_select(plat *p, int nfds, fd_set *r, fd_set *w, long ms)
{
    struct timeval tv;
    char buf[64];
    int n, bits = 0;
    if (p->tick) {
        long t = p->tick(p->tick_arg);
        if (t >= 0 && (ms < 0 || t < ms)) ms = t;
    }
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    FD_SET(p->fds[0], r);
    if (p->fds[0] >= nfds) nfds = p->fds[0] + 1;
    n = select(nfds, r, w, NULL, ms < 0 ? NULL : &tv);
    if (n <= 0) { FD_ZERO(r); FD_ZERO(w); }
    else if (FD_ISSET(p->fds[0], r)) { bits |= PLAT_WOKE; while (read(p->fds[0], buf, sizeof buf) > 0) ; }
    if (broke || __atomic_load_n(&p->stop, __ATOMIC_ACQUIRE)) bits |= PLAT_BREAK;
    return bits;
}

static void addr(struct sockaddr_in *a, uint32_t ip, uint16_t port)
{
    memset(a, 0, sizeof *a);
    a->sin_family = AF_INET;
    a->sin_addr.s_addr = htonl(ip);
    a->sin_port = htons(port);
}

int plat_listen(plat *p, uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    int one = 1, s = socket(AF_INET, SOCK_STREAM, 0);
    (void)p;
    addr(&a, ip, port);
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16) || nonblock(s)) { close(s); return -1; }
    return s;
}

int plat_accept(plat *p, int ls)
{
    int fd = accept(ls, NULL, NULL);
    (void)p;
    if (fd >= 0) nonblock(fd);
    return fd;
}

int plat_connect(plat *p, uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    (void)p;
    addr(&a, ip, port);
    if (s < 0) return -1;
    nonblock(s);
    if (connect(s, (struct sockaddr *)&a, sizeof a) && errno != EINPROGRESS) { close(s); return -1; }
    return s;
}

int plat_connected(plat *p, int fd)
{
    int e = 0;
    socklen_t n = sizeof e;
    (void)p;
    return getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &n) == 0 && e == 0;
}

static long result(ssize_t k)
{
    if (k >= 0) return (long)k;
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? PLAT_AGAIN : PLAT_ERROR;
}

long plat_recv(plat *p, int fd, char *b, size_t n) { (void)p; return result(recv(fd, b, n, 0)); }
long plat_send(plat *p, int fd, const char *b, size_t n) { (void)p; return result(send(fd, b, n, 0)); }
void plat_shutdown_send(plat *p, int fd) { (void)p; shutdown(fd, SHUT_WR); }
void plat_close(plat *p, int fd) { (void)p; close(fd); }
int plat_fd_ok(int fd) { return fd >= 0 && fd < FD_SETSIZE; }

#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
int plat_local_ipv4(plat *p, uint32_t *out, int max)
{
    struct ifaddrs *all, *a;
    int n = 0;
    (void)p;
    if (getifaddrs(&all)) return 0;
    for (a = all; a && n < max; a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET) {
            uint32_t v = ntohl(((struct sockaddr_in *)(void *)a->ifa_addr)->sin_addr.s_addr);
            if (v >> 24 != 127) out[n++] = v;
        }
    freeifaddrs(all);
    return n;
}

int plat_hostname(plat *p, char *buf, size_t n)
{
    (void)p;
    if (!n || gethostname(buf, n)) return 0;
    buf[n - 1] = 0;
    return buf[0] != 0;
}
