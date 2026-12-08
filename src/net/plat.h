/* What the network code needs from the system. One implementation per platform;
 * everything above is the same source on AROS and on the test host. No state
 * outside struct plat: a program may run several endpoints, each with its own plat
 * in its own task. */
#ifndef MCP_PLAT_H
#define MCP_PLAT_H
#include "../core/mcp_pool.h"

#define PLAT_AGAIN (-1)
#define PLAT_ERROR (-2)
#define PLAT_WOKE  1
#define PLAT_BREAK 2
#define PLAT_MAX_WORKERS 4

typedef struct plat plat;

#ifdef __AROS__
#define __CONFIG_ROADSHOW__
#include <exec/types.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
struct plat {
    struct Library *sockbase;
    struct MsgPort *tport;
    struct timerequest *timer;
    struct SignalSemaphore sem;
    struct Task *owner;
    BYTE wake_sig, join_sig;
    ULONG wake_mask;
    struct { struct Task *volatile task; ULONG mask; int wanted; } wk[PLAT_MAX_WORKERS];
    volatile int running, up, stop;
    void (*fn)(void *, int);
    void *arg;
    unsigned long tick_mask;
    long (*tick)(void *);
    void *tick_arg;
    mcp_pool_ops ops;
};
#else
#include <sys/types.h>
#include <sys/select.h>
#include <pthread.h>
struct plat {
    pthread_mutex_t mu, wm;
    pthread_cond_t wc;
    int fds[2], flags[PLAT_MAX_WORKERS], started;
    pthread_t threads[PLAT_MAX_WORKERS];
    struct { plat *p; int i; } wk[PLAT_MAX_WORKERS];
    int stop;
    void (*fn)(void *, int);
    void *arg;
    long (*tick)(void *);
    void *tick_arg;
    mcp_pool_ops ops;
};
#endif

int plat_init(plat *p);             /* by the task that will own the sockets; 0 on failure */
#ifdef __AROS__
int plat_init_local(plat *p);       /* clock and workers only; select with nfds == 0 */
#endif
void plat_done(plat *p);
void plat_stop(plat *p);            /* from any task: PLAT_BREAK at the next wait */

/* Starts n workers running fn(arg, index); 0 on failure: join, some may run. */
int plat_workers_start(plat *p, int n, unsigned long stack, void (*fn)(void *, int), void *arg);
void plat_worker_wait(plat *p, int index);      /* until wake_workers; latched */
void plat_workers_join(plat *p);

uint32_t plat_ms(plat *p);          /* monotonic, wraps; compare by difference */
void plat_sleep(int ms);

/* Waits for the sets, wake_owner, a break or ms (-1: none). Returns PLAT_ bits;
 * the sets are cleared when nothing is ready. */
int plat_select(plat *p, int nfds, fd_set *r, fd_set *w, long ms);

/* Optional work in the owner task: called before every wait, after signals or
 * time may have passed; returns the longest wait it allows, ms, or -1. mask
 * holds extra exec signals to wake for (AROS only). */
void plat_set_tick(plat *p, unsigned long mask, long (*fn)(void *), void *arg);

/* Sockets are non-blocking. ip is host order. */
int plat_listen(plat *p, uint32_t ip, uint16_t port);
int plat_accept(plat *p, int ls);
int plat_connect(plat *p, uint32_t ip, uint16_t port);       /* in progress or done */
int plat_connected(plat *p, int fd);         /* after writable: 1 ok, 0 failed */
long plat_recv(plat *p, int fd, char *buf, size_t n);        /* 0: peer closed */
long plat_send(plat *p, int fd, const char *buf, size_t n);
void plat_shutdown_send(plat *p, int fd);
void plat_close(plat *p, int fd);
int plat_fd_ok(int fd);             /* fits in fd_set */

/* This machine's own identity, as the stack knows it (ISSUE-0014: what a publication may let in as
 * Host). IPv4 addresses of its interfaces, loopback left out, host order; how many. */
int plat_local_ipv4(plat *p, uint32_t *out, int max);
int plat_hostname(plat *p, char *buf, size_t n);         /* 1 and a NUL-terminated name, or 0 */

#endif
