/* Test host platform. */
#define _GNU_SOURCE
#include "plat.h"
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER, wm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wc = PTHREAD_COND_INITIALIZER;
static int wake_fd[2], flags[PLAT_MAX_WORKERS], nworkers;
static pthread_t threads[PLAT_MAX_WORKERS];
static void (*worker_fn)(int);
static volatile sig_atomic_t broke;

static void on_signal(int s) { (void)s; broke = 1; }
static void lock(void *c) { (void)c; pthread_mutex_lock(&mu); }
static void unlock(void *c) { (void)c; pthread_mutex_unlock(&mu); }
static void wake_workers(void *c)
{
    (void)c;
    pthread_mutex_lock(&wm);
    for (int i = 0; i < PLAT_MAX_WORKERS; i++) flags[i] = 1;
    pthread_cond_broadcast(&wc);
    pthread_mutex_unlock(&wm);
}
static void wake_owner(void *c) { (void)c; if (write(wake_fd[1], "x", 1) < 0) {} }

const mcp_pool_ops *plat_pool_ops(void)
{
    static const mcp_pool_ops o = { lock, unlock, wake_workers, wake_owner, NULL };
    return &o;
}

static int nonblock(int fd) { return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }

int plat_init(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (pipe(wake_fd)) return 0;
    nonblock(wake_fd[0]);
    nonblock(wake_fd[1]);
    return 1;
}

void plat_done(void) { close(wake_fd[0]); close(wake_fd[1]); }

static void *entry(void *v) { worker_fn((int)(intptr_t)v); return NULL; }

int plat_workers_start(int n, void (*fn)(int))
{
    worker_fn = fn;
    for (nworkers = 0; nworkers < n; nworkers++)
        if (pthread_create(&threads[nworkers], NULL, entry, (void *)(intptr_t)nworkers)) return 0;
    return 1;
}

void plat_worker_wait(int i)
{
    pthread_mutex_lock(&wm);
    while (!flags[i]) pthread_cond_wait(&wc, &wm);
    flags[i] = 0;
    pthread_mutex_unlock(&wm);
}

void plat_workers_join(void) { while (nworkers) pthread_join(threads[--nworkers], NULL); }

uint32_t plat_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

void plat_sleep(int ms) { usleep((useconds_t)ms * 1000); }

static unsigned long tick_mask;
static long (*tick_fn)(void *);
static void *tick_arg;

void plat_set_tick(unsigned long mask, long (*fn)(void *), void *arg)
{
    tick_mask = mask;
    tick_fn = fn;
    tick_arg = arg;
}

static long tick(long ms)
{
    long t = tick_fn ? tick_fn(tick_arg) : -1;
    return t >= 0 && (ms < 0 || t < ms) ? t : ms;
}

int plat_select(int nfds, fd_set *r, fd_set *w, long ms)
{
    struct timeval tv;
    char buf[64];
    int n, bits = 0;
    (void)tick_mask;
    ms = tick(ms);
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    FD_SET(wake_fd[0], r);
    if (wake_fd[0] >= nfds) nfds = wake_fd[0] + 1;
    n = select(nfds, r, w, NULL, ms < 0 ? NULL : &tv);
    if (n <= 0) { FD_ZERO(r); FD_ZERO(w); }
    else if (FD_ISSET(wake_fd[0], r)) { bits |= PLAT_WOKE; while (read(wake_fd[0], buf, sizeof buf) > 0) ; }
    if (broke) bits |= PLAT_BREAK;
    return bits;
}

static void addr(struct sockaddr_in *a, uint32_t ip, uint16_t port)
{
    memset(a, 0, sizeof *a);
    a->sin_family = AF_INET;
    a->sin_addr.s_addr = htonl(ip);
    a->sin_port = htons(port);
}

int plat_listen(uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    int one = 1, s = socket(AF_INET, SOCK_STREAM, 0);
    addr(&a, ip, port);
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16) || nonblock(s)) { close(s); return -1; }
    return s;
}

int plat_accept(int ls)
{
    int fd = accept(ls, NULL, NULL);
    if (fd >= 0) nonblock(fd);
    return fd;
}

int plat_connect(uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    addr(&a, ip, port);
    if (s < 0) return -1;
    nonblock(s);
    if (connect(s, (struct sockaddr *)&a, sizeof a) && errno != EINPROGRESS) { close(s); return -1; }
    return s;
}

int plat_connected(int fd)
{
    int e = 0;
    socklen_t n = sizeof e;
    return getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &n) == 0 && e == 0;
}

static long result(ssize_t k)
{
    if (k >= 0) return (long)k;
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? PLAT_AGAIN : PLAT_ERROR;
}

long plat_recv(int fd, char *b, size_t n) { return result(recv(fd, b, n, 0)); }
long plat_send(int fd, const char *b, size_t n) { return result(send(fd, b, n, 0)); }
void plat_shutdown_send(int fd) { shutdown(fd, SHUT_WR); }
void plat_close(int fd) { close(fd); }
int plat_fd_ok(int fd) { return fd >= 0 && fd < FD_SETSIZE; }
