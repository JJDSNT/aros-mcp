/* mcp.library, ISSUE-0014: discovery of MCP endpoints announced by DNS-SD, as a client function.
 * Independent of any endpoint and of any provider; DNS-SD stays dnssd.library's and mdnsd's.
 *
 * A find is one block made at creation (room for a number of entries). One task runs it at a
 * time: it browses _agents._tcp with subtype _mcp for the time given, resolves every instance and
 * keeps those whose TXT says proto=mcp and whose path, target and port are usable (as mcpdiscover).
 * A find is a snapshot over the time given, not a follow. Names are compared without regard to
 * case (RFC 6762 section 16). Each instance is resolved once, at most RESOLVING at a time, its
 * resolve cancelled when answered or when the instance goes. After LOST, or when mdnsd begins again,
 * the browse begins again within the time left (at most RESTARTS times) and what is not found again
 * is said removed. Discovery is not trust: nothing found is contacted here. A run is (find, turn);
 * any task may cancel a turn, as for calls; the run looks at least every 80 ms.
 *
 * aros-development-team/AROS#2447 (closed) would have put browse, resolve and follow into
 * dnssd.library 2 (DNSSD_FindA()); if that is ever accepted upstream, this find may move onto it
 * and lose its own browsing. Nothing of it is used or copied here. */
#include "mcplib_int.h"
#include <exec/memory.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#ifdef MCP_NO_DNSSD
/* Built without DNS-SD (an SDK without dnssd.library's headers): every run is MCPR_NODNSSD, as
 * when the library is missing at run time. */
typedef struct DNSSDOperation *DNSSDOperationRef;
#else
#include <dnssd/dnssd.h>
#define __DNSSD_NOLIBBASE__
#include <proto/dnssd.h>
#endif
#include <string.h>

#define FIND_MAGIC 0x4d434644UL
#define RESOLVING 4                 /* resolves at a time */
#define RESTARTS 3                  /* browses begun again after LOST or a restart of mdnsd */
enum { FS_IDLE, FS_RUNNING, FS_ABANDONED };

struct mcp_find {
    struct MinNode link;            /* in the library's list (L5); first */
    ULONG magic;
    struct McpBase *base;
    struct SignalSemaphore sem;
    int state;
    uint64_t turn, cancel_turn;
    volatile int cancelled;
    ULONG runner;
    int count, cap, outcome;
    struct find_op { DNSSDOperationRef op; ULONG id, iface; int state; char name[64]; } *ops;   /* as many as entries kept */
    struct McpFound *found;
    int *seen;                      /* the browse generation that last saw each entry */
    int gen;
};
enum { OP_FREE, OP_PENDING, OP_RESOLVING, OP_DONE };

static mcp_find *valid(void *h) { mcp_find *f = h; return f && f->magic == FIND_MAGIC ? f : NULL; }

mcp_find *find_create(struct McpBase *b, struct TagItem *tags)
{
    int cap = (int)GetTagData(MCPD_Max, 16, tags);
    mcp_find *f;
    if (cap < 1 || cap > 256) return NULL;
    /* One block: the entries, their generations, and as many instances followed in a run as entries
     * kept (before ISSUE-0024 O6 a fixed 16, which capped a run below MCPD_Max). */
    if (!(f = AllocVec(sizeof *f + (size_t)cap * (sizeof(struct McpFound) + sizeof(struct find_op) + sizeof(int)), MEMF_ANY | MEMF_CLEAR))) return NULL;
    f->ops = (struct find_op *)(f + 1);             /* pointers first: aligned after the header */
    f->found = (struct McpFound *)(f->ops + cap);
    f->seen = (int *)(f->found + cap);
    f->cap = cap;
    f->magic = FIND_MAGIC;
    f->base = b;
    InitSemaphore(&f->sem);
    Forbid();
    AddTail((struct List *)&b->b_finds, (struct Node *)&f->link);
    Permit();
    return f;
}

static void not_running(mcp_find *f)
{
    Forbid();
    if (f->state == FS_RUNNING && f->base->b_running) f->base->b_running--;
    if (f->state == FS_RUNNING) f->state = FS_IDLE;
    f->runner = 0;
    Permit();
}

/* The start of a run: its turn, the entries cleared, running. MCPR_OK or MCPR_BUSY. */
static LONG begin(mcp_find *f)
{
    ObtainSemaphore(&f->sem);
    if (f->state == FS_ABANDONED) f->state = FS_IDLE;
    if (f->state != FS_IDLE) { ReleaseSemaphore(&f->sem); return MCPR_BUSY; }
    f->turn++;
    f->cancelled = f->cancel_turn == f->turn;
    f->count = 0;
    f->gen = 0;
    memset(f->ops, 0, (size_t)f->cap * sizeof *f->ops);
    Forbid();
    f->state = FS_RUNNING;
    f->runner = GetETaskID(FindTask(NULL));
    f->base->b_running++;
    Permit();
    ReleaseSemaphore(&f->sem);
    return MCPR_OK;
}

static LONG end(mcp_find *f, LONG out)
{
    ObtainSemaphore(&f->sem);
    if (f->cancelled && out == MCPR_OK) out = MCPR_CANCELLED;
    f->outcome = (int)out;
    not_running(f);
    ReleaseSemaphore(&f->sem);
    return out;
}

#ifdef MCP_NO_DNSSD
LONG find_run(mcp_find *f, ULONG ms)
{
    LONG rc;
    (void)ms;
    if (!(f = valid(f))) return MCPR_BADARGS;
    if ((rc = begin(f)) != MCPR_OK) return rc;
    return end(f, f->cancelled ? MCPR_CANCELLED : MCPR_NODNSSD);
}
#endif

#ifndef MCP_NO_DNSSD
/* DNS names without regard to case (ASCII), RFC 6762 section 16. */
static int nameeq(const char *a, const UBYTE *b, ULONG n)
{
    ULONG i;
    if (strlen(a) != n) return 0;
    for (i = 0; i < n; i++) {
        UBYTE x = (UBYTE)a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

static const UBYTE *part(const struct DNSSDEvent *e, const struct DNSSDRef *r)
{
    if (!r->dr_Size || r->dr_Offset > e->de_Size || r->dr_Size > e->de_Size - r->dr_Offset) return NULL;
    return (const UBYTE *)e + r->dr_Offset;
}

/* First value of key wins (RFC 6763 6.4); keys are case-insensitive. */
static const UBYTE *txt(const struct DNSSDEvent *e, const char *key, ULONG *len)
{
    const UBYTE *t = part(e, &e->de_TXT);
    ULONG n = t ? e->de_TXT.dr_Size : 0, i = 0, k = strlen(key);
    while (i < n) {
        ULONG l = t[i++], c;
        if (l > n - i) return NULL;
        if (l > k && t[i + k] == '=') {
            for (c = 0; c < k && (t[i + c] | 0x20) == (UBYTE)(key[c] | 0x20); c++) ;
            if (c == k) { *len = l - k - 1; return t + i + k + 1; }
        }
        i += l;
    }
    return NULL;
}

/* Text from the network: printable ASCII only, and no quote or backslash (they could break a
 * line a caller prints or parses), else '?'. As mcpdiscover shows it. */
static void copy(char *d, size_t cap, const UBYTE *s, ULONG n)
{
    ULONG i;
    if (n >= cap) n = (ULONG)cap - 1;
    for (i = 0; i < n; i++) d[i] = s[i] >= 0x20 && s[i] < 0x7F && s[i] != '"' && s[i] != '\\' ? (char)s[i] : '?';
    d[n] = 0;
}

/* Starts pending resolves while fewer than RESOLVING run. */
static void pump(struct Library *DNSSDBase, mcp_find *f, DNSSDSessionRef s)
{
    int i, active = 0;
    for (i = 0; i < f->cap; i++) active += f->ops[i].state == OP_RESOLVING;
    for (i = 0; i < f->cap && active < RESOLVING; i++)
        if (f->ops[i].state == OP_PENDING) {
            struct TagItem tags[] = { { DNSSD_Interface, f->ops[i].iface }, { DNSSD_Timeout, 5 }, { TAG_DONE, 0 } };
            if (DNSSD_ResolveA(s, f->ops[i].name, "_agents._tcp", &f->ops[i].op, tags) != DNSSD_OK) {
                f->ops[i].op = NULL;
                f->ops[i].state = OP_DONE;          /* not this time */
                continue;
            }
            f->ops[i].id = DNSSD_OperationID(f->ops[i].op);
            f->ops[i].state = OP_RESOLVING;
            active++;
        }
}

/* An instance browsed: known by name (without regard to case) and link; queued for one resolve. */
static void add(mcp_find *f, const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    int i, slot = -1;
    if (!in || e->de_Instance.dr_Size > 63) return;
    for (i = 0; i < f->cap; i++) {
        if (f->ops[i].state == OP_FREE) { if (slot < 0) slot = i; }
        else if (f->ops[i].iface == e->de_Interface && nameeq(f->ops[i].name, in, e->de_Instance.dr_Size)) {
            int k;
            if (f->ops[i].state == OP_DONE)           /* seen again (after a LOST): still there */
                for (k = 0; k < f->count; k++)
                    if (!strcmp(f->found[k].name, f->ops[i].name) && f->found[k].iface == e->de_Interface) f->seen[k] = f->gen;
            return;
        }
    }
    if (slot < 0) return;
    memcpy(f->ops[slot].name, in, e->de_Instance.dr_Size);
    f->ops[slot].name[e->de_Instance.dr_Size] = 0;
    f->ops[slot].iface = e->de_Interface;
    f->ops[slot].state = OP_PENDING;
}

static void found(struct Library *DNSSDBase, mcp_find *f, const struct DNSSDEvent *e)
{
    ULONG pl = 0, vl = 0, rl = 0, i;
    const UBYTE *proto = txt(e, "proto", &rl), *path = txt(e, "path", &pl), *ver = txt(e, "proto-ver", &vl);
    const UBYTE *target = part(e, &e->de_Target), *addrs = part(e, &e->de_Addresses);
    struct McpFound *m = NULL;
    char host[256];
    int k;
    if (!proto || rl != 3 || memcmp(proto, "mcp", 3) || !path || !pl || path[0] != '/' || !target || !e->de_Port ||
        DNSSD_NameToText(target, e->de_Target.dr_Size, host, sizeof host) < 0) return;
    for (i = 0; i < pl; i++) if (path[i] <= 0x20 || path[i] >= 0x7F) return;
    for (k = 0; k < f->cap; k++) if (f->ops[k].state == OP_RESOLVING && f->ops[k].id == e->de_Operation) break;
    if (k == f->cap) return;
    DNSSD_Cancel(f->ops[k].op);                         /* once is enough: a snapshot */
    f->ops[k].op = NULL;
    f->ops[k].state = OP_DONE;
    for (i = 0; i < (ULONG)f->count; i++)
        if (!strcmp(f->found[i].name, f->ops[k].name) && f->found[i].iface == e->de_Interface) m = &f->found[i];
    if (!m) { if (f->count >= f->cap) return; m = &f->found[f->count++]; }
    f->seen[m - f->found] = f->gen;
    memset(m, 0, sizeof *m);
    copy(m->name, sizeof m->name, (const UBYTE *)f->ops[k].name, strlen(f->ops[k].name));
    copy(m->host, sizeof m->host, (const UBYTE *)host, strlen(host));
    copy(m->path, sizeof m->path, path, pl);
    if (ver) copy(m->version, sizeof m->version, ver, vl);
    m->port = e->de_Port;
    m->iface = e->de_Interface;
    {   /* every address, IPv4 first, at most 4 */
        int pass;
        for (pass = 0; pass < 2; pass++)
            for (i = 0; addrs && i < e->de_AddressCount && m->naddr < 4; i++) {
                const struct DNSSDAddress *a = (const struct DNSSDAddress *)addrs + i;
                if (a->da_Family != (pass ? DNSSD_FAMILY_IPV6 : DNSSD_FAMILY_IPV4)) continue;
                m->family[m->naddr] = (UBYTE)a->da_Family;
                memcpy(m->addr[m->naddr], a->da_Bytes, pass ? 16 : 4);
                m->naddr++;
                if (!pass && !m->has_ipv4) {
                    m->has_ipv4 = 1;
                    m->ipv4 = (ULONG)a->da_Bytes[0] << 24 | (ULONG)a->da_Bytes[1] << 16 | (ULONG)a->da_Bytes[2] << 8 | a->da_Bytes[3];
                }
            }
    }
}

static void gone(struct Library *DNSSDBase, mcp_find *f, const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    int i;
    if (!in) return;
    for (i = 0; i < f->count; i++)
        if (f->found[i].iface == e->de_Interface && nameeq(f->found[i].name, in, e->de_Instance.dr_Size)) f->found[i].removed = 1;
    for (i = 0; i < f->cap; i++)
        if (f->ops[i].state != OP_FREE && f->ops[i].iface == e->de_Interface && nameeq(f->ops[i].name, in, e->de_Instance.dr_Size)) {
            if (f->ops[i].op) DNSSD_Cancel(f->ops[i].op);   /* its resolve goes with it */
            f->ops[i].op = NULL;
            f->ops[i].state = OP_FREE;
        }
}

/* Milliseconds since a DateStamp, by dos's clock (ticks of 20 ms). */
static LONG since(const struct DateStamp *a)
{
    struct DateStamp b;
    DateStamp(&b);
    return ((b.ds_Days - a->ds_Days) * 1440 + (b.ds_Minute - a->ds_Minute)) * 60000 + (b.ds_Tick - a->ds_Tick) * 20;
}


LONG find_run(mcp_find *f, ULONG ms)
{
    static const ULONG step = 4;                    /* ticks between looks */
    struct Library *DNSSDBase = NULL;
    struct MsgPort *port = NULL;
    DNSSDSessionRef s = NULL;
    DNSSDOperationRef browse = NULL;
    struct TagItem tags[] = { { DNSSD_Subtype, (IPTR)"_mcp" }, { TAG_DONE, 0 } };
    ULONG raw[1024];
    struct DNSSDEvent *e = (struct DNSSDEvent *)raw;
    LONG rc, out = MCPR_OK, i, restarts = 0, retry = 0;
    struct DateStamp start;
    LONG left;
    if (!(f = valid(f))) return MCPR_BADARGS;
    if ((rc = begin(f)) != MCPR_OK) return rc;

    DateStamp(&start);
    if (f->cancelled) out = MCPR_CANCELLED;
    else if (!(DNSSDBase = OpenLibrary(DNSSDNAME, DNSSD_VERSION)) || !(port = CreateMsgPort())) out = MCPR_NODNSSD;
    else if (DNSSD_OpenSessionA(&s, port, NULL) != DNSSD_OK || DNSSD_BrowseA(s, "_agents._tcp", &browse, tags) != DNSSD_OK)
        out = MCPR_NODNSSD;
    while (out == MCPR_OK && (left = (LONG)ms - since(&start)) > 0) {
        int again = 0;                              /* 1: LOST, 2: the session is gone (mdnsd began again) */
        while (s) {
            ULONG size = sizeof raw;
            rc = DNSSD_ReadEvent(s, e, &size);
            if (rc == DNSSD_ERR_EMPTY) break;
            if (rc != DNSSD_OK) { again = 2; break; }
            switch (e->de_Kind) {
            case DNSSD_EVENT_ADD: if (browse && e->de_Operation == DNSSD_OperationID(browse)) add(f, e); break;
            case DNSSD_EVENT_REMOVE: if (browse && e->de_Operation == DNSSD_OperationID(browse)) gone(DNSSDBase, f, e); break;
            case DNSSD_EVENT_RESOLVED: found(DNSSDBase, f, e); break;
            case DNSSD_EVENT_LOST: again = 1; break;
            case DNSSD_EVENT_END:
                for (i = 0; i < f->cap; i++)
                    if (f->ops[i].state == OP_RESOLVING && f->ops[i].id == e->de_Operation) { f->ops[i].op = NULL; f->ops[i].state = OP_DONE; }
                if (browse && e->de_Operation == DNSSD_OperationID(browse)) again = 2;
                break;
            }
            if (again) break;
        }
        if (again) {
            /* What was resolving is dropped; what was known must be seen again, or it is said
             * removed at the end. */
            f->gen++;
            for (i = 0; i < f->cap; i++) {
                if (f->ops[i].op && again == 1) DNSSD_Cancel(f->ops[i].op);
                f->ops[i].op = NULL;
                if (f->ops[i].state == OP_RESOLVING || f->ops[i].state == OP_PENDING) f->ops[i].state = OP_FREE;
            }
            if (again == 2) { DNSSD_CloseSession(s); s = NULL; }    /* stale: a new one, when mdnsd is back */
            else if (browse) DNSSD_Cancel(browse);
            browse = NULL;
            if (restarts >= RESTARTS) out = MCPR_CLOSED;
            retry = 0;
        }
        /* Begin the browse again, once a second while mdnsd is not there, within the time left;
         * RESTARTS counts the browses begun again, not the tries. */
        if (out == MCPR_OK && !browse && retry-- <= 0) {
            if (!s && DNSSD_OpenSessionA(&s, port, NULL) != DNSSD_OK) s = NULL;
            if (s && DNSSD_BrowseA(s, "_agents._tcp", &browse, tags) == DNSSD_OK) restarts++;
            else browse = NULL;
            retry = 50 / (LONG)step;
        }
        if (out == MCPR_OK && browse) pump(DNSSDBase, f, s);
        if (f->cancelled) out = MCPR_CANCELLED;
        if (out != MCPR_OK) break;
        left = (LONG)ms - since(&start);           /* the time given is kept by the clock, not by counted waits */
        if (left <= 0) break;
        Delay(left < (LONG)step * 20 ? (ULONG)(left / 20) + 1 : step);
    }
    if (out == MCPR_OK && !browse) out = MCPR_CLOSED;   /* the time ran out with mdnsd away */
    if (restarts)                                   /* not found again after a restart: gone */
        for (i = 0; i < f->count; i++) if (f->seen[i] != f->gen) f->found[i].removed = 1;
    if (s) DNSSD_CloseSession(s);
    if (port) { while (GetMsg(port)) ; DeleteMsgPort(port); }
    if (DNSSDBase) CloseLibrary(DNSSDBase);
    return end(f, out);
}
#endif

LONG find_cancel(mcp_find *f, const uint64_t *turn)
{
    LONG r = 0;
    if (!(f = valid(f)) || !turn) return 0;
    ObtainSemaphore(&f->sem);
    if (*turn == f->turn && f->state == FS_RUNNING && !f->cancelled) { f->cancelled = 1; r = 1; }
    else if (*turn == f->turn + 1 && f->state != FS_RUNNING) { f->cancel_turn = *turn; r = 1; }
    ReleaseSemaphore(&f->sem);
    return r;
}

LONG find_turn(mcp_find *f, uint64_t *out)
{
    if (!(f = valid(f)) || !out) return 0;
    ObtainSemaphore(&f->sem);
    *out = f->state == FS_RUNNING ? f->turn : f->turn + 1;
    ReleaseSemaphore(&f->sem);
    return 1;
}

LONG find_count(mcp_find *f)
{
    LONG n;
    if (!(f = valid(f))) return -1;
    ObtainSemaphore(&f->sem);
    n = f->state == FS_RUNNING ? -1 : f->count;
    ReleaseSemaphore(&f->sem);
    return n;
}

LONG find_entry(mcp_find *f, ULONG i, struct McpFound *out)
{
    LONG ok = 0;
    if (!(f = valid(f)) || !out) return 0;
    ObtainSemaphore(&f->sem);
    if (f->state != FS_RUNNING && i < (ULONG)f->count) { *out = f->found[i]; ok = 1; }
    ReleaseSemaphore(&f->sem);
    return ok;
}

LONG find_dispose(mcp_find *f)
{
    if (!f) return 1;
    if (!(f = valid(f))) return 0;
    ObtainSemaphore(&f->sem);
    if (f->state == FS_RUNNING) { ReleaseSemaphore(&f->sem); return 0; }
    f->magic = 0;
    ReleaseSemaphore(&f->sem);
    Forbid();
    Remove((struct Node *)&f->link);
    Permit();
    FreeVec(f);
    return 1;
}

/* L5, under Forbid(): its runner is gone. Its dnssd session was the dead task's. */
void find_task_gone(mcp_find *f, ULONG id)
{
    if (f->runner != id || f->state != FS_RUNNING) return;
    f->state = FS_ABANDONED;
    f->runner = 0;
    if (f->base->b_running) f->base->b_running--;
}

void find_free(mcp_find *f) { f->magic = 0; FreeVec(f); }
