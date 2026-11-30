/* AROS platform: bsdsocket.library, exec signals, dos processes. The sockets
 * belong to the task that called plat_init(); workers never touch them. */
#include "plat.h"
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <dos/dostags.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/socket.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <string.h>

struct Library *SocketBase;

static struct SignalSemaphore sem;
static struct Task *owner;
static BYTE wake_sig = -1, join_sig = -1;
static ULONG wake_mask;

static struct {
    struct Task *task;
    ULONG mask;
    int index;
} wk[PLAT_MAX_WORKERS];
static volatile int running;
static void (*worker_fn)(int);

static void lock(void *c) { (void)c; ObtainSemaphore(&sem); }
static void unlock(void *c) { (void)c; ReleaseSemaphore(&sem); }

static void wake_workers(void *c)
{
    int i;
    (void)c;
    Forbid();
    for (i = 0; i < PLAT_MAX_WORKERS; i++)
        if (wk[i].task) Signal(wk[i].task, wk[i].mask);
    Permit();
}

static void wake_owner(void *c) { (void)c; Signal(owner, wake_mask); }

const mcp_pool_ops *plat_pool_ops(void)
{
    static const mcp_pool_ops o = { lock, unlock, wake_workers, wake_owner, NULL };
    return &o;
}

int plat_init(void)
{
    InitSemaphore(&sem);
    owner = FindTask(NULL);
    wake_sig = AllocSignal(-1);
    join_sig = AllocSignal(-1);
    if (wake_sig >= 0) wake_mask = 1UL << wake_sig;
    SocketBase = OpenLibrary("bsdsocket.library", 4);
    if (wake_sig < 0 || join_sig < 0 || !SocketBase) {
        plat_done();
        return 0;
    }
    return 1;
}

void plat_done(void)
{
    if (SocketBase) CloseLibrary(SocketBase);
    SocketBase = NULL;
    if (wake_sig >= 0) FreeSignal(wake_sig);
    if (join_sig >= 0) FreeSignal(join_sig);
    wake_sig = join_sig = -1;
}

/* A worker announces itself once its signal exists, and leaves under Forbid()
 * so that the owner cannot unload this code before the process is gone. */
static void worker_entry(void)
{
    struct Task *me = FindTask(NULL);
    BYTE sig = AllocSignal(-1);
    int i = -1;

    if (sig >= 0) {
        Forbid();
        for (i = 0; i < PLAT_MAX_WORKERS; i++)
            if (wk[i].index >= 0 && !wk[i].task) {
                wk[i].mask = 1UL << sig;
                wk[i].task = me;
                break;
            }
        Permit();
        if (i < PLAT_MAX_WORKERS) worker_fn(i);
        else i = -1;
    }
    Forbid();
    if (i >= 0) wk[i].task = NULL;
    if (sig >= 0) FreeSignal(sig);
    running--;
    Signal(owner, 1UL << join_sig);
}

int plat_workers_start(int n, void (*fn)(int))
{
    int i;
    worker_fn = fn;
    for (i = 0; i < PLAT_MAX_WORKERS; i++) {
        wk[i].task = NULL;
        wk[i].index = i < n ? i : -1;
    }
    for (i = 0; i < n; i++) {
        struct TagItem tags[] = {
            { NP_Entry, (IPTR)worker_entry },
            { NP_Name, (IPTR)"mcp worker" },
            { NP_StackSize, 32768 },
            { TAG_DONE, 0 }
        };
        Forbid();
        running++;
        Permit();
        if (!CreateNewProc(tags)) {
            Forbid();
            running--;
            Permit();
            return 0;
        }
    }
    return 1;
}

void plat_worker_wait(int i) { Wait(wk[i].mask); }

void plat_workers_join(void)
{
    for (;;) {
        int n;
        Forbid();
        n = running;
        Permit();
        if (!n) return;
        Wait(1UL << join_sig);
    }
}

uint32_t plat_ms(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return (uint32_t)(((uint32_t)d.ds_Days * 1440u + (uint32_t)d.ds_Minute) * 60000u + (uint32_t)d.ds_Tick * 20u);
}

void plat_sleep(int ms) { Delay(ms / 20 + 1); }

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
    ULONG mask = wake_mask | SIGBREAKF_CTRL_C | tick_mask;
    LONG n;
    ms = tick(ms);
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    n = WaitSelect(nfds, r, w, NULL, ms < 0 ? NULL : &tv, &mask);
    if (n <= 0) { FD_ZERO(r); FD_ZERO(w); }
    return (mask & wake_mask ? PLAT_WOKE : 0) | (mask & SIGBREAKF_CTRL_C ? PLAT_BREAK : 0);
}

static void addr(struct sockaddr_in *a, uint32_t ip, uint16_t port)
{
    memset(a, 0, sizeof *a);
    a->sin_len = sizeof *a;
    a->sin_family = AF_INET;
    a->sin_addr.s_addr = htonl(ip);
    a->sin_port = htons(port);
}

static void nonblock(LONG s)
{
    LONG one = 1;
    IoctlSocket(s, FIONBIO, (char *)&one);
}

int plat_listen(uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    LONG one = 1, s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    addr(&a, ip, port);
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)) { CloseSocket(s); return -1; }
    nonblock(s);
    return s;
}

int plat_accept(int ls)
{
    LONG fd = accept(ls, NULL, NULL);
    if (fd >= 0) nonblock(fd);
    return fd;
}

int plat_connect(uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    LONG s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    addr(&a, ip, port);
    nonblock(s);
    if (connect(s, (struct sockaddr *)&a, sizeof a) && Errno() != EINPROGRESS) { CloseSocket(s); return -1; }
    return s;
}

int plat_connected(int fd)
{
    LONG e = 0;
    socklen_t n = sizeof e;
    return getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &n) == 0 && e == 0;
}

static long result(LONG k)
{
    LONG e;
    if (k >= 0) return k;
    e = Errno();
    return e == EAGAIN || e == EWOULDBLOCK || e == EINTR ? PLAT_AGAIN : PLAT_ERROR;
}

long plat_recv(int fd, char *b, size_t n) { return result(recv(fd, b, n, 0)); }
long plat_send(int fd, const char *b, size_t n) { return result(send(fd, (APTR)b, n, 0)); }
void plat_shutdown_send(int fd) { shutdown(fd, 1); }
void plat_close(int fd) { CloseSocket(fd); }
int plat_fd_ok(int fd) { return fd >= 0 && fd < FD_SETSIZE; }
