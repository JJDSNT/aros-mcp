/* mcp.library, ISSUE-0014: discovery of MCP endpoints announced by DNS-SD, as a client function.
 * Independent of any endpoint and of any provider; DNS-SD stays dnssd.library's and mdnsd's.
 *
 * A find is one block made at creation (room for a number of entries). One task runs it at a
 * time: it browses _agents._tcp with subtype _mcp for the time given, resolves every instance and
 * keeps those whose TXT says proto=mcp and whose path, target and port are usable (as mcpdiscover).
 * Discovery is not trust: nothing found is contacted here. A run is (find, turn); any task may
 * cancel a turn, as for calls; the run looks at least every 80 ms. */
#include "mcplib_int.h"
#include <dnssd/dnssd.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#define __DNSSD_NOLIBBASE__
#include <proto/dnssd.h>
#include <string.h>

#define FIND_MAGIC 0x4d434644UL
#define MAX_OPS 16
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
    struct { DNSSDOperationRef op; ULONG id, iface; char name[64]; } ops[MAX_OPS];
    struct McpFound *found;
};

static mcp_find *valid(void *h) { mcp_find *f = h; return f && f->magic == FIND_MAGIC ? f : NULL; }

mcp_find *find_create(struct McpBase *b, struct TagItem *tags)
{
    int cap = (int)GetTagData(MCPD_Max, 16, tags);
    mcp_find *f;
    if (cap < 1 || cap > 256) return NULL;
    if (!(f = AllocVec(sizeof *f + (size_t)cap * sizeof(struct McpFound), MEMF_ANY | MEMF_CLEAR))) return NULL;
    f->found = (struct McpFound *)(f + 1);
    f->cap = cap;
    f->magic = FIND_MAGIC;
    f->base = b;
    InitSemaphore(&f->sem);
    Forbid();
    AddTail((struct List *)&b->b_finds, (struct Node *)&f->link);
    Permit();
    return f;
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

static void resolve(struct Library *DNSSDBase, mcp_find *f, DNSSDSessionRef s, const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    struct TagItem tags[] = { { DNSSD_Interface, e->de_Interface }, { DNSSD_Timeout, 0 }, { TAG_DONE, 0 } };
    int i, slot = -1;
    if (!in || e->de_Instance.dr_Size > 63) return;
    for (i = 0; i < MAX_OPS; i++) {
        if (!f->ops[i].op) slot = i;
        else if (strlen(f->ops[i].name) == e->de_Instance.dr_Size && !memcmp(f->ops[i].name, in, e->de_Instance.dr_Size) &&
                 f->ops[i].iface == e->de_Interface) return;
    }
    if (slot < 0) return;
    memcpy(f->ops[slot].name, in, e->de_Instance.dr_Size);
    f->ops[slot].name[e->de_Instance.dr_Size] = 0;
    if (DNSSD_ResolveA(s, f->ops[slot].name, "_agents._tcp", &f->ops[slot].op, tags) != DNSSD_OK) { f->ops[slot].op = NULL; return; }
    f->ops[slot].id = DNSSD_OperationID(f->ops[slot].op);
    f->ops[slot].iface = e->de_Interface;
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
    for (k = 0; k < MAX_OPS; k++) if (f->ops[k].op && f->ops[k].id == e->de_Operation) break;
    if (k == MAX_OPS) return;
    for (i = 0; i < (ULONG)f->count; i++)               /* RESOLVED comes again on a change */
        if (!strcmp(f->found[i].name, f->ops[k].name) && f->found[i].iface == e->de_Interface) m = &f->found[i];
    if (!m) { if (f->count >= f->cap) return; m = &f->found[f->count++]; }
    memset(m, 0, sizeof *m);
    copy(m->name, sizeof m->name, (const UBYTE *)f->ops[k].name, strlen(f->ops[k].name));
    copy(m->host, sizeof m->host, (const UBYTE *)host, strlen(host));
    copy(m->path, sizeof m->path, path, pl);
    if (ver) copy(m->version, sizeof m->version, ver, vl);
    m->port = e->de_Port;
    m->iface = e->de_Interface;
    for (i = 0; addrs && i < e->de_AddressCount; i++) {
        const struct DNSSDAddress *a = (const struct DNSSDAddress *)addrs + i;
        if (a->da_Family == DNSSD_FAMILY_IPV4 && !m->has_ipv4) {
            m->has_ipv4 = 1;
            m->ipv4 = (ULONG)a->da_Bytes[0] << 24 | (ULONG)a->da_Bytes[1] << 16 | (ULONG)a->da_Bytes[2] << 8 | a->da_Bytes[3];
        }
    }
}

static void gone(mcp_find *f, const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    int i;
    if (!in) return;
    for (i = 0; i < f->count; i++)
        if (strlen(f->found[i].name) == e->de_Instance.dr_Size && !memcmp(f->found[i].name, in, e->de_Instance.dr_Size) &&
            f->found[i].iface == e->de_Interface) f->found[i].removed = 1;
}

static void not_running(mcp_find *f)
{
    Forbid();
    if (f->state == FS_RUNNING && f->base->b_running) f->base->b_running--;
    if (f->state == FS_RUNNING) f->state = FS_IDLE;
    f->runner = 0;
    Permit();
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
    LONG rc, out = MCPR_OK, ticks = (LONG)(ms / 20) + 1, i;
    if (!(f = valid(f))) return MCPR_BADARGS;
    ObtainSemaphore(&f->sem);
    if (f->state == FS_ABANDONED) f->state = FS_IDLE;
    if (f->state != FS_IDLE) { ReleaseSemaphore(&f->sem); return MCPR_BUSY; }
    f->turn++;
    f->cancelled = f->cancel_turn == f->turn;
    f->count = 0;
    memset(f->ops, 0, sizeof f->ops);
    Forbid();
    f->state = FS_RUNNING;
    f->runner = GetETaskID(FindTask(NULL));
    f->base->b_running++;
    Permit();
    ReleaseSemaphore(&f->sem);

    if (f->cancelled) out = MCPR_CANCELLED;
    else if (!(DNSSDBase = OpenLibrary(DNSSDNAME, DNSSD_VERSION)) || !(port = CreateMsgPort())) out = MCPR_NODNSSD;
    else if (DNSSD_OpenSessionA(&s, port, NULL) != DNSSD_OK || DNSSD_BrowseA(s, "_agents._tcp", &browse, tags) != DNSSD_OK)
        out = MCPR_NODNSSD;
    while (out == MCPR_OK && ticks > 0) {
        for (;;) {
            ULONG size = sizeof raw;
            rc = DNSSD_ReadEvent(s, e, &size);
            if (rc == DNSSD_ERR_EMPTY) break;
            if (rc != DNSSD_OK) { out = MCPR_CLOSED; break; }
            switch (e->de_Kind) {
            case DNSSD_EVENT_ADD: resolve(DNSSDBase, f, s, e); break;
            case DNSSD_EVENT_REMOVE: if (e->de_Operation == DNSSD_OperationID(browse)) gone(f, e); break;
            case DNSSD_EVENT_RESOLVED: found(DNSSDBase, f, e); break;
            case DNSSD_EVENT_LOST: out = MCPR_CLOSED; break;
            case DNSSD_EVENT_END:
                for (i = 0; i < MAX_OPS; i++) if (f->ops[i].op && f->ops[i].id == e->de_Operation) f->ops[i].op = NULL;
                if (e->de_Operation == DNSSD_OperationID(browse)) out = MCPR_CLOSED;
                break;
            }
            if (out != MCPR_OK) break;
        }
        if (f->cancelled) out = MCPR_CANCELLED;
        if (out != MCPR_OK) break;
        Delay(step);
        ticks -= (LONG)step;
    }
    if (s) DNSSD_CloseSession(s);
    if (port) { while (GetMsg(port)) ; DeleteMsgPort(port); }
    if (DNSSDBase) CloseLibrary(DNSSDBase);
    ObtainSemaphore(&f->sem);
    if (f->cancelled && out == MCPR_OK) out = MCPR_CANCELLED;
    f->outcome = (int)out;
    not_running(f);
    ReleaseSemaphore(&f->sem);
    return out;
}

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
