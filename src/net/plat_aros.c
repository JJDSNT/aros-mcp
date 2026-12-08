/* AROS platform: bsdsocket.library, exec signals, dos processes. The sockets
 * belong to the task that called plat_init(); workers never touch them. */
#define __SOCKET_NOLIBBASE__
#define __BSDSOCKET_NOLIBBASE__
#include "plat.h"
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#define __TIMER_NOLIBBASE__
#include <proto/timer.h>
#include <proto/socket.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <errno.h>
#include <string.h>

/* bsdsocket.library's base is per task, hence per plat. */
#define BASE struct Library *SocketBase = p->sockbase

static void lock(void *c) { ObtainSemaphore(&((plat *)c)->sem); }
static void unlock(void *c) { ReleaseSemaphore(&((plat *)c)->sem); }

static void wake_workers(void *c)
{
    plat *p = c;
    int i;
    Forbid();
    for (i = 0; i < PLAT_MAX_WORKERS; i++)
        if (p->wk[i].task) Signal(p->wk[i].task, p->wk[i].mask);
    Permit();
}

static void wake_owner(void *c)
{
    plat *p = c;
    Forbid();
    if (p->owner) Signal(p->owner, p->wake_mask);
    Permit();
}

static int init(plat *p, int sockets)
{
    memset(p, 0, sizeof *p);
    InitSemaphore(&p->sem);
    p->owner = FindTask(NULL);
    p->wake_sig = AllocSignal(-1);
    p->join_sig = AllocSignal(-1);
    if (p->wake_sig >= 0) p->wake_mask = 1UL << p->wake_sig;
    if (sockets) p->sockbase = OpenLibrary("bsdsocket.library", 4);
    p->ops.lock = lock;
    p->ops.unlock = unlock;
    p->ops.wake_workers = wake_workers;
    p->ops.wake_owner = wake_owner;
    p->ops.ctx = p;
    p->tport = CreateMsgPort();
    if (p->tport) p->timer = (struct timerequest *)CreateIORequest(p->tport, sizeof *p->timer);
    if (p->timer && OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)p->timer, 0)) {
        DeleteIORequest((struct IORequest *)p->timer);
        p->timer = NULL;
    }
    if (p->wake_sig < 0 || p->join_sig < 0 || (sockets && !p->sockbase) || !p->timer) {
        plat_done(p);
        return 0;
    }
    return 1;
}

int plat_init(plat *p) { return init(p, 1); }
int plat_init_local(plat *p) { return init(p, 0); }

void plat_done(plat *p)
{
    if (p->sockbase) CloseLibrary(p->sockbase);
    p->sockbase = NULL;
    if (p->timer) {
        CloseDevice((struct IORequest *)p->timer);
        DeleteIORequest((struct IORequest *)p->timer);
    }
    if (p->tport) DeleteMsgPort(p->tport);
    p->timer = NULL;
    p->tport = NULL;
    if (p->wake_sig >= 0) FreeSignal(p->wake_sig);
    if (p->join_sig >= 0) FreeSignal(p->join_sig);
    p->wake_sig = p->join_sig = -1;
}

void plat_stop(plat *p)
{
    p->stop = 1;
    wake_owner(p);
}

/* A worker announces itself once its signal exists, and leaves under Forbid()
 * so that the owner cannot unload this code before the process is gone. */
static void worker_entry(void)
{
    struct Task *me = FindTask(NULL);
    plat *p = me->tc_UserData;
    BYTE sig = AllocSignal(-1);
    int i = PLAT_MAX_WORKERS;

    if (sig >= 0) {
        Forbid();
        for (i = 0; i < PLAT_MAX_WORKERS; i++)
            if (p->wk[i].wanted) {
                p->wk[i].wanted = 0;
                p->wk[i].mask = 1UL << sig;
                p->wk[i].task = me;
                p->up++;
                if (p->owner) Signal(p->owner, 1UL << p->join_sig);
                break;
            }
        Permit();
        if (i < PLAT_MAX_WORKERS) p->fn(p->arg, i);
    }
    Forbid();
    if (i < PLAT_MAX_WORKERS) p->wk[i].task = NULL;
    if (sig >= 0) FreeSignal(sig);
    p->running--;
    if (p->owner) Signal(p->owner, 1UL << p->join_sig);
}

int plat_workers_start(plat *p, int n, unsigned long stack, void (*fn)(void *, int), void *arg)
{
    int i;
    p->fn = fn;
    p->arg = arg;
    p->up = 0;
    for (i = 0; i < PLAT_MAX_WORKERS; i++) {
        p->wk[i].task = NULL;
        p->wk[i].wanted = i < n;
    }
    for (i = 0; i < n; i++) {
        struct TagItem tags[] = {
            { NP_Entry, (IPTR)worker_entry },
            { NP_Name, (IPTR)"mcp worker" },
            { NP_StackSize, stack },
            { NP_UserData, (IPTR)p },
            { TAG_DONE, 0 }
        };
        Forbid();
        p->running++;
        Permit();
        if (!CreateNewProc(tags)) {
            Forbid();
            p->running--;
            Permit();
            return 0;
        }
    }
    /* Started is not running: each says that it has its signal, or is gone. */
    for (;;) {
        int up, running;
        Forbid();
        up = p->up;
        running = p->running;
        Permit();
        if (up == n) return 1;
        if (running < n) return 0;
        Wait(1UL << p->join_sig);
    }
}

void plat_worker_wait(plat *p, int i) { Wait(p->wk[i].mask); }

void plat_workers_join(plat *p)
{
    for (;;) {
        int n;
        Forbid();
        n = p->running;
        Permit();
        if (!n) return;
        Wait(1UL << p->join_sig);
    }
}

/* Not the time of day, which can be set while requests run. */
uint32_t plat_ms(plat *p)
{
    struct Device *TimerBase = p->timer->tr_node.io_Device;
    struct timeval t;
    GetUpTime(&t);
    return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_usec / 1000u;
}

void plat_sleep(int ms) { Delay(ms / 20 + 1); }

void plat_set_tick(plat *p, unsigned long mask, long (*fn)(void *), void *arg)
{
    p->tick_mask = mask;
    p->tick = fn;
    p->tick_arg = arg;
}

static int local_wait(plat *p, long ms)
{
    ULONG timer_mask, mask;
    if (!ms) return p->stop ? PLAT_BREAK : 0;
    if (ms < 0) {
        Wait(p->wake_mask);
        return p->stop ? PLAT_BREAK : PLAT_WOKE;
    }
    timer_mask = 1UL << p->tport->mp_SigBit;
    p->timer->tr_node.io_Command = TR_ADDREQUEST;
    p->timer->tr_time.tv_secs = ms / 1000;
    p->timer->tr_time.tv_micro = (ms % 1000) * 1000;
    SendIO((struct IORequest *)p->timer);
    mask = Wait(p->wake_mask | timer_mask);
    if (!CheckIO((struct IORequest *)p->timer)) AbortIO((struct IORequest *)p->timer);
    WaitIO((struct IORequest *)p->timer);
    SetSignal(0, timer_mask);
    return (mask & p->wake_mask ? PLAT_WOKE : 0) | (p->stop ? PLAT_BREAK : 0);
}

int plat_select(plat *p, int nfds, fd_set *r, fd_set *w, long ms)
{
    BASE;
    struct timeval tv;
    ULONG mask = p->wake_mask | SIGBREAKF_CTRL_C | p->tick_mask;
    LONG n;
    if (!p->sockbase) return local_wait(p, ms);
    if (p->tick) {
        long t = p->tick(p->tick_arg);
        if (t >= 0 && (ms < 0 || t < ms)) ms = t;
    }
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    n = WaitSelect(nfds, r, w, NULL, ms < 0 ? NULL : &tv, &mask);
    if (n <= 0) { FD_ZERO(r); FD_ZERO(w); }
    return (mask & p->wake_mask ? PLAT_WOKE : 0) | (mask & SIGBREAKF_CTRL_C || p->stop ? PLAT_BREAK : 0);
}

static void addr(struct sockaddr_in *a, uint32_t ip, uint16_t port)
{
    memset(a, 0, sizeof *a);
    a->sin_len = sizeof *a;
    a->sin_family = AF_INET;
    a->sin_addr.s_addr = htonl(ip);
    a->sin_port = htons(port);
}

static void nonblock(plat *p, LONG s)
{
    BASE;
    LONG one = 1;
    IoctlSocket(s, FIONBIO, (char *)&one);
}

int plat_listen(plat *p, uint32_t ip, uint16_t port)
{
    BASE;
    struct sockaddr_in a;
    LONG one = 1, s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    addr(&a, ip, port);
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)) { CloseSocket(s); return -1; }
    nonblock(p, s);
    return s;
}

int plat_accept(plat *p, int ls)
{
    BASE;
    LONG fd = accept(ls, NULL, NULL);
    if (fd >= 0) nonblock(p, fd);
    return fd;
}

int plat_connect(plat *p, uint32_t ip, uint16_t port)
{
    BASE;
    struct sockaddr_in a;
    LONG s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    addr(&a, ip, port);
    nonblock(p, s);
    if (connect(s, (struct sockaddr *)&a, sizeof a) && Errno() != EINPROGRESS) { CloseSocket(s); return -1; }
    return s;
}

int plat_connected(plat *p, int fd)
{
    BASE;
    LONG e = 0;
    socklen_t n = sizeof e;
    return getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &n) == 0 && e == 0;
}

static long result(plat *p, LONG k)
{
    BASE;
    LONG e;
    if (k >= 0) return k;
    e = Errno();
    return e == EAGAIN || e == EWOULDBLOCK || e == EINTR ? PLAT_AGAIN : PLAT_ERROR;
}

long plat_recv(plat *p, int fd, char *b, size_t n) { BASE; return result(p, recv(fd, b, n, 0)); }
long plat_send(plat *p, int fd, const char *b, size_t n) { BASE; return result(p, send(fd, (APTR)b, n, 0)); }
void plat_shutdown_send(plat *p, int fd) { BASE; shutdown(fd, 1); }
void plat_close(plat *p, int fd) { BASE; CloseSocket(fd); }
int plat_fd_ok(int fd) { return fd >= 0 && fd < FD_SETSIZE; }

int plat_local_ipv4(plat *p, uint32_t *out, int max)
{
    BASE;
    char buf[2048];
    struct ifconf ifc;
    int i, n = 0;
    LONG s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    ifc.ifc_len = sizeof buf;
    ifc.ifc_buf = buf;
    if (IoctlSocket(s, SIOCGIFCONF, (char *)&ifc) == 0)
        for (i = 0; i < ifc.ifc_len && n < max; ) {          /* entries as C:ifconfig walks them */
            struct ifreq *r = (struct ifreq *)(buf + i);
            i += (int)sizeof r->ifr_name +
                 (r->ifr_addr.sa_len > sizeof(struct sockaddr) ? r->ifr_addr.sa_len : (int)sizeof(struct sockaddr));
            if (r->ifr_addr.sa_family == AF_INET) {
                uint32_t a = ntohl(((struct sockaddr_in *)&r->ifr_addr)->sin_addr.s_addr);
                if (a >> 24 != 127) out[n++] = a;
            }
        }
    CloseSocket(s);
    return n;
}

int plat_hostname(plat *p, char *buf, size_t n)
{
    BASE;
    if (!n || gethostname(buf, (LONG)n) != 0) return 0;
    buf[n - 1] = 0;
    return buf[0] != 0;
}
