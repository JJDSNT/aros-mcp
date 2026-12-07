/* mcpdiscover [SECONDS] - MCP servers announced on the link, by
 * _mcp._sub._agents._tcp. Discovery is not trust: nothing is contacted.
 * Built with MCP_VIA_LIB, the discovery is mcp.library's (ISSUE-0014): the same lines, given at
 * the end of the time instead of as they come. Also:
 *   mcpdiscover WATCH SECONDS [MAX n] [RUN ms] [EVERY ms] [MISSES n]
 * follows discovery over time (mcp_watch, ISSUE-0024 O6): ADDED, CHANGED, REMOVED and DROPPED
 * lines as they happen, until SECONDS pass or Ctrl-C, then the table and a WATCH summary line. */
#include "mcp_build.h"
#ifdef MCP_VIA_LIB
#include "../lib/mcplib_priv.h"
#include <dnssd/dnssd.h>
#include <proto/exec.h>
#include <stdio.h>
#include <stdlib.h>
#include "mcp_watch.h"
#include <dos/dos.h>
#include <proto/dos.h>
#include <string.h>
struct Library *McpLibBase;

static void show_item(const char *what, const mcp_disc_item *it)
{
    printf("%s %s \"%s\" host %s", what, it->key, it->name, it->host);
    if (it->version[0]) printf(" proto-ver %s", it->version);
    printf("\n");
    fflush(stdout);
}

static long arg(int argc, char **argv, const char *key, long d)
{
    int i;
    for (i = 1; i + 1 < argc; i++) if (!strcasecmp(argv[i], key)) return atol(argv[i + 1]);
    return d;
}

static int watch(int argc, char **argv)
{
    static const char *const kinds[] = { "", "ADDED", "CHANGED", "REMOVED", "DROPPED" };
    mcp_watch_cfg cfg;
    mcp_watch_stats st;
    mcp_watch_ev ev;
    mcp_watch *w;
    const char *why = "";
    long secs = argc > 2 ? atol(argv[2]) : 30, t;
    mcp_disc_item *table;
    int n, i, broke = 0;
    memset(&cfg, 0, sizeof cfg);
    cfg.cap = (int)arg(argc, argv, "MAX", 32);
    cfg.run_ms = (ULONG)arg(argc, argv, "RUN", 3000);
    cfg.every_ms = (ULONG)arg(argc, argv, "EVERY", 5000);
    cfg.misses = (int)arg(argc, argv, "MISSES", 2);
    printf("WATCH starting max %d run %lu every %lu misses %d\n", cfg.cap, (unsigned long)cfg.run_ms, (unsigned long)cfg.every_ms, cfg.misses);
    fflush(stdout);
    ULONG m0 = AvailMem(MEMF_ANY), m1, mmin, m2;     /* after the first output: stdout's buffer is not the watch's */
    if (!(w = mcp_watch_start(&cfg, &why))) { printf("WATCH refused: %s\n", why); return 20; }
    m1 = mmin = AvailMem(MEMF_ANY);
    printf("WATCH started\n");
    fflush(stdout);
    for (t = 0; t < secs * 50 && !broke; t += 5) {
        ULONG got = SetSignal(0, mcp_watch_mask(w) | SIGBREAKF_CTRL_C);
        if (got & SIGBREAKF_CTRL_C) broke = 1;
        while (mcp_watch_take(w, &ev)) show_item(kinds[ev.kind], &ev.it);
        { ULONG m = AvailMem(MEMF_ANY); if (m < mmin) mmin = m; }
        if (!broke) Delay(5);
    }
    while (mcp_watch_take(w, &ev)) show_item(kinds[ev.kind], &ev.it);
    mcp_watch_stats_get(w, &st);
    table = AllocVec((ULONG)st.cap * sizeof *table, MEMF_ANY);
    n = table ? mcp_watch_snapshot(w, table, st.cap) : 0;
    {
        struct DateStamp a, b;
        DateStamp(&a);
        mcp_watch_stop(w);
        DateStamp(&b);
        for (i = 0; i < n; i++) show_item("TABLE", &table[i]);
        if (table) FreeVec(table);
        printf("WATCH runs %lu failed %lu count %d cap %d dropped %lu lost %lu last %ld stop_ms %ld%s\n", st.runs_ok, st.runs_failed,
               st.count, st.cap, st.dropped, st.lost_events, (long)st.last_rc,
               (long)(((b.ds_Minute - a.ds_Minute) * 60 * 50 + (b.ds_Tick - a.ds_Tick)) * 20), broke ? " (break)" : "");
        /* What the watch took, as AvailMem saw it in this process: at start (its block, the find's
         * block, its process), at the lowest while it ran (dnssd sessions and resolves included), and
         * what was not back after it stopped. Other tasks' allocations show too: a quiet system only. */
        m2 = AvailMem(MEMF_ANY);                    /* after the snapshot's copy is freed */
        printf("WATCH mem start %ld peak %ld kept_after_stop %ld\n", (long)(m0 - m1), (long)(m0 - mmin), (long)(m0 - m2));
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct TagItem t[] = { { MCPD_Max, 32 }, { TAG_DONE, 0 } };
    struct McpFound m;
    APTR f;
    LONG rc, n, i;
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }
    if (argc > 1 && !strcasecmp(argv[1], "WATCH")) { rc = watch(argc, argv); CloseLibrary(McpLibBase); return (int)rc; }
    if (!(f = McpFindCreate(t))) { printf("no memory\n"); CloseLibrary(McpLibBase); return 20; }
    rc = McpFindRun(f, (ULONG)(argc > 1 ? atol(argv[1]) : 5) * 1000);
    if (rc == MCPR_NODNSSD) printf("no dnssd.library\n");
    else if (rc != MCPR_OK) printf("browse ended: %ld\n", (long)rc);
    n = McpFindCount(f);
    for (i = 0; i < n && McpFindEntry(f, (ULONG)i, &m); i++) {
        if (m.removed) { printf("REMOVE \"%s\" interface %lu\n", m.name, (unsigned long)m.iface); continue; }
        printf("SERVER \"%s\" https://%s:%u%s", m.name, m.host, m.port, m.path);
        if (m.version[0]) printf(" proto-ver %s", m.version);
        {
            int a, k;
            for (a = 0; a < m.naddr; a++) {
                if (m.family[a] == DNSSD_FAMILY_IPV4) printf(" %u.%u.%u.%u", m.addr[a][0], m.addr[a][1], m.addr[a][2], m.addr[a][3]);
                else { printf(" ["); for (k = 0; k < 16; k += 2) printf("%s%x", k ? ":" : "", m.addr[a][k] << 8 | m.addr[a][k + 1]); printf("]"); }
            }
        }
        printf("\n");
    }
    McpFindDispose(f);
    CloseLibrary(McpLibBase);
    return rc == MCPR_OK ? 0 : 10;
}
#else
#include <dnssd/dnssd.h>
#include <dos/dos.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/dnssd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = MCP_VER("mcpdiscover 0.1 (30.11.2026)");
struct Library *DNSSDBase;

#define MAX_OPS 16
static struct {
    DNSSDOperationRef op;
    ULONG id, iface;
    char name[64];
} ops[MAX_OPS];
static DNSSDSessionRef session;

static const UBYTE *part(const struct DNSSDEvent *e, const struct DNSSDRef *r)
{
    if (!r->dr_Size || r->dr_Offset > e->de_Size || r->dr_Size > e->de_Size - r->dr_Offset) return NULL;
    return (const UBYTE *)e + r->dr_Offset;
}

/* Followed until cancelled: RESOLVED comes again when the service changes. */
/* Names and TXT come from the network: show printable ASCII only. */
static void show(const UBYTE *s, ULONG n)
{
    ULONG i;
    for (i = 0; i < n; i++) putchar(s[i] >= 0x20 && s[i] < 0x7F && s[i] != '"' && s[i] != '\\' ? s[i] : '?');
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

static void resolve(const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    struct TagItem tags[] = { { DNSSD_Interface, e->de_Interface }, { DNSSD_Timeout, 0 }, { TAG_DONE, 0 } };
    char name[64];
    int i, slot = -1;

    if (!in || e->de_Instance.dr_Size > 63) return;
    memcpy(name, in, e->de_Instance.dr_Size);
    name[e->de_Instance.dr_Size] = 0;
    for (i = 0; i < MAX_OPS; i++) {
        if (!ops[i].op) slot = i;
        else if (!strcmp(ops[i].name, name) && ops[i].iface == e->de_Interface) return;
    }
    if (slot < 0) { printf("too many services, \"%s\" ignored\n", name); return; }
    if (DNSSD_ResolveA(session, name, "_agents._tcp", &ops[slot].op, tags) != DNSSD_OK) { ops[slot].op = NULL; return; }
    ops[slot].id = DNSSD_OperationID(ops[slot].op);
    ops[slot].iface = e->de_Interface;
    strcpy(ops[slot].name, name);
}

static void gone(const struct DNSSDEvent *e)
{
    const UBYTE *in = part(e, &e->de_Instance);
    int i;
    printf("REMOVE \"");
    if (in) show(in, e->de_Instance.dr_Size);
    printf("\" interface %lu\n", (unsigned long)e->de_Interface);
    for (i = 0; i < MAX_OPS; i++)
        if (ops[i].op && in && ops[i].iface == e->de_Interface && strlen(ops[i].name) == e->de_Instance.dr_Size &&
            !memcmp(ops[i].name, in, e->de_Instance.dr_Size)) {
            DNSSD_Cancel(ops[i].op);
            ops[i].op = NULL;
        }
}

static void found(const struct DNSSDEvent *e)
{
    ULONG pl = 0, vl = 0, rl = 0, i;
    const UBYTE *proto = txt(e, "proto", &rl), *path = txt(e, "path", &pl), *ver = txt(e, "proto-ver", &vl);
    const UBYTE *target = part(e, &e->de_Target), *addrs = part(e, &e->de_Addresses);
    char host[256];
    int k;

    if (!proto || rl != 3 || memcmp(proto, "mcp", 3) || !path || !pl || path[0] != '/' || !target || !e->de_Port ||
        DNSSD_NameToText(target, e->de_Target.dr_Size, host, sizeof host) < 0) {
        printf("IGNORED a record without usable proto, path, host or port\n");
        return;
    }
    for (i = 0; i < pl; i++) if (path[i] <= 0x20 || path[i] >= 0x7F) { printf("IGNORED a path with unsafe characters\n"); return; }
    for (k = 0; k < MAX_OPS; k++) if (ops[k].op && ops[k].id == e->de_Operation) break;
    printf("SERVER \"");
    if (k < MAX_OPS) show((const UBYTE *)ops[k].name, strlen(ops[k].name));
    printf("\" https://");
    show((const UBYTE *)host, strlen(host));
    printf(":%u", e->de_Port);
    show(path, pl);
    if (ver) { printf(" proto-ver "); show(ver, vl); }
    for (i = 0; addrs && i < e->de_AddressCount; i++) {
        const struct DNSSDAddress *a = (const struct DNSSDAddress *)addrs + i;
        if (a->da_Family == DNSSD_FAMILY_IPV4)
            printf(" %u.%u.%u.%u", a->da_Bytes[0], a->da_Bytes[1], a->da_Bytes[2], a->da_Bytes[3]);
        else if (a->da_Family == DNSSD_FAMILY_IPV6) {
            printf(" [");
            for (k = 0; k < 16; k += 2) printf("%s%x", k ? ":" : "", a->da_Bytes[k] << 8 | a->da_Bytes[k + 1]);
            printf("%%%lu]", (unsigned long)a->da_Interface);
        }
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    static ULONG raw[4096];
    struct DNSSDEvent *e = (struct DNSSDEvent *)raw;
    struct MsgPort *port = NULL;
    DNSSDOperationRef browse = NULL;
    struct TagItem tags[] = { { DNSSD_Subtype, (IPTR)"_mcp" }, { TAG_DONE, 0 } };
    LONG rc, left = (argc > 1 ? atol(argv[1]) : 5) * 5, result = 20, i;

    DNSSDBase = OpenLibrary(DNSSDNAME, DNSSD_VERSION);
    if (DNSSDBase) port = CreateMsgPort();
    if (!port) printf("no dnssd.library\n");
    else if ((rc = DNSSD_OpenSessionA(&session, port, NULL)) != DNSSD_OK) printf("session: %ld\n", (long)rc);
    else if ((rc = DNSSD_BrowseA(session, "_agents._tcp", &browse, tags)) != DNSSD_OK) printf("browse: %ld\n", (long)rc);
    else {
        result = 0;
        while (left-- > 0 && result == 0) {
            if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) break;
            for (;;) {
                ULONG size = sizeof raw;
                rc = DNSSD_ReadEvent(session, e, &size);
                if (rc == DNSSD_ERR_EMPTY) break;
                if (rc != DNSSD_OK) { printf("session lost: %ld\n", (long)rc); result = 10; break; }
                switch (e->de_Kind) {
                case DNSSD_EVENT_ADD: resolve(e); break;
                case DNSSD_EVENT_REMOVE: if (e->de_Operation == DNSSD_OperationID(browse)) gone(e); break;
                case DNSSD_EVENT_RESOLVED: found(e); break;
                case DNSSD_EVENT_LOST: printf("events lost\n"); result = 10; break;
                case DNSSD_EVENT_END:
                    for (i = 0; i < MAX_OPS; i++) if (ops[i].op && ops[i].id == e->de_Operation) ops[i].op = NULL;
                    if (e->de_Operation == DNSSD_OperationID(browse)) { printf("browse ended: %ld\n", (long)e->de_Result); result = 10; }
                    break;
                }
                if (result) break;
            }
            fflush(stdout);
            if (!result) Delay(10);
        }
    }
    if (session) DNSSD_CloseSession(session);
    if (port) { while (GetMsg(port)) ; DeleteMsgPort(port); }
    if (DNSSDBase) CloseLibrary(DNSSDBase);
    return result;
}
#endif
