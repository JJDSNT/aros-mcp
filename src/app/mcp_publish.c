/* DNS-SD publication of an endpoint through dnssd.library (M3, ISSUE-0014). One source for the
 * linked programs and for mcp.library: built with MCP_PUBLISH_IN_LIBRARY, the library base is the
 * publication's own (no global, several endpoints at once), nothing is printed, and what happened
 * is kept in the structure (registered, lost). DNS-SD stays dnssd.library's and mdnsd's. */
#include "mcp_publish.h"
#include "../net/plat.h"
#include "../core/mcp_server.h"
#ifdef MCP_NO_DNSSD
/* Built without DNS-SD (an SDK without dnssd.library's headers): the endpoint runs and is never
 * announced, as when dnssd.library is missing at run time. */
#ifndef MCP_PUBLISH_IN_LIBRARY
#include <stdio.h>
#endif
void mcp_publish_start(mcp_publish *p, struct plat *net)
{
    p->net = net;
#ifndef MCP_PUBLISH_IN_LIBRARY
    printf("dnssd: built without DNS-SD, not published\n");
#endif
}
void mcp_publish_stop(mcp_publish *p) { p->registered = 0; }
unsigned long mcp_publish_mask(const mcp_publish *p) { (void)p; return 0; }
long mcp_publish_tick(void *p) { (void)p; return -1; }
#else
#include <dnssd/dnssd.h>
#include <exec/ports.h>
#include <proto/exec.h>
#ifdef MCP_PUBLISH_IN_LIBRARY
#define __DNSSD_NOLIBBASE__
#include <proto/dnssd.h>
#define BASE(p) struct Library *DNSSDBase = (struct Library *)(p)->base
#define SAY(...) ((void)0)
#else
#include <proto/dnssd.h>
#include <stdio.h>
struct Library *DNSSDBase;
#define BASE(p) (void)(p)
#define SAY(...) printf(__VA_ARGS__)
#endif
#include <string.h>

#define RETRY_MS 5000

static void put(UBYTE *b, ULONG *n, const char *s)
{
    ULONG k = strlen(s);
    b[(*n)++] = (UBYTE)k;
    memcpy(b + *n, s, k);
    *n += k;
}

/* draft-jakab-dawn-agent-discovery-mdns-01, section 6.2: the endpoint it
 * describes is https; this server is not, so publication is a test feature. */
static LONG try_register(mcp_publish *p)
{
    BASE(p);
    UBYTE txt[128];
    ULONG n = 0;
    DNSSDSessionRef s = NULL;
    DNSSDOperationRef op = NULL;
    LONG rc;

    put(txt, &n, "txtvers=1");
    put(txt, &n, "proto=mcp");
    put(txt, &n, "path=/mcp");
    put(txt, &n, "proto-ver=" MCP_PROTOCOL_VERSION);
    rc = DNSSD_OpenSessionA(&s, p->msgport, NULL);
    if (rc == DNSSD_OK) {
        struct TagItem tags[] = {
            { DNSSD_Subtype, (IPTR)"_mcp" },
            { DNSSD_TXT, (IPTR)txt },
            { DNSSD_TXTLength, n },
            { TAG_DONE, 0 }
        };
        rc = DNSSD_RegisterA(s, (CONST_STRPTR)p->name, (CONST_STRPTR)"_agents._tcp", p->port, &op, tags);
        if (rc != DNSSD_OK) DNSSD_CloseSession(s);
    }
    if (rc == DNSSD_OK) {
        p->session = s;
        p->op = op;
    }
    return rc;
}

/* Text without the C library. */
static size_t cat(char *d, size_t at, size_t cap, const char *s)
{
    while (*s && at + 1 < cap) d[at++] = *s++;
    d[at] = 0;
    return at;
}
static size_t cat_dec(char *d, size_t at, size_t cap, unsigned v)
{
    char t[12];
    int k = 0;
    do t[k++] = (char)('0' + v % 10); while ((v /= 10) && k < 11);
    while (k && at + 1 < cap) d[at++] = t[--k];
    d[at] = 0;
    return at;
}

/* After a registration: resolve this very instance to learn the names it is announced under, and
 * keep following it: mdnsd announces again when this machine's addresses change (it rescans every
 * few seconds), and each RESOLVED rebuilds the list at once, checked against the interfaces as they
 * are then. Every minute the follow is begun again as a safety net. Only this endpoint's own record
 * is followed; this is not a discovery. */
static void learn(mcp_publish *p, const UBYTE *instance, ULONG n)
{
    BASE(p);
    struct TagItem tags[] = { { DNSSD_Timeout, 0 }, { TAG_DONE, 0 } };      /* 0: followed until cancelled */
    DNSSDOperationRef op = NULL;
    if (!p->hosts || p->slots < 1 || !instance || !n || n > 63 || !p->session) return;
    if (p->rop) { DNSSD_Cancel(p->rop); p->follows_ended++; }  /* never two at once */
    p->rop = NULL;
    if ((const char *)instance != p->instance) {
        memcpy(p->instance, instance, n);
        p->instance[n] = 0;
    }
    p->learned_at = plat_ms(p->net);
    if (DNSSD_ResolveA(p->session, (CONST_STRPTR)p->instance, (CONST_STRPTR)"_agents._tcp", &op, tags) == DNSSD_OK) {
        p->rop = op;
        p->rop_id = DNSSD_OperationID(op);
        p->follows++;
    }
}

/* The dynamic part of the Host allowlist, emptied. */
static void forget(mcp_publish *p)
{
    int i;
    if (!p->hosts) return;
    for (i = 0; i < p->slots; i++) p->hosts[i] = NULL;
}

/* "name" or "name." equals this machine's mDNS name, without regard to case: the first label of
 * its host name and ".local", as mdnsd makes it (mdnsHostFqdn(): "amiga1.example.org" answers as
 * "amiga1.local"). A host renamed by mdnsd after a conflict ("amiga1-2.local") does not match and
 * is refused; its addresses still are let in. */
static int own_name(mcp_publish *p, const char *name)
{
    char me[72];
    size_t i, n;
    if (!plat_hostname(p->net, me, 64)) return 0;
    for (n = 0; me[n] && me[n] != '.'; n++) ;
    me[n] = 0;
    if (!n) return 0;
    cat(me, n, sizeof me, ".local");
    n = strlen(me);
    for (i = 0; i < n && name[i]; i++) {
        char x = name[i], y = me[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return i == n && (!name[i] || (name[i] == '.' && !name[i + 1]));
}

static int own_address(mcp_publish *p, const UBYTE b[4])
{
    uint32_t mine[8], v = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    int i, n = plat_local_ipv4(p->net, mine, 8);
    for (i = 0; i < n; i++) if (mine[i] == v) return 1;
    return 0;
}

static void announced(mcp_publish *p, const struct DNSSDEvent *e)
{
    BASE(p);
    const UBYTE *t = e->de_Target.dr_Size ? (const UBYTE *)e + e->de_Target.dr_Offset : NULL;
    const UBYTE *a = e->de_AddressCount ? (const UBYTE *)e + e->de_Addresses.dr_Offset : NULL;
    char host[256];
    int k = 0, i;
    size_t at;
    p->learned_at = plat_ms(p->net);
    if (e->de_Port != (UWORD)p->port) {             /* not this endpoint's announcement */
        p->refused++;
        forget(p);
        return;
    }
    if (t && e->de_Target.dr_Offset + e->de_Target.dr_Size <= e->de_Size &&
        DNSSD_NameToText(t, e->de_Target.dr_Size, host, sizeof host) >= 0 && host[0] && !own_name(p, host)) p->refused++;
    else if (t && host[0] && k < p->slots && k < 5) {
        at = cat(p->announced[k], 0, sizeof p->announced[k], host);
        if (at && p->announced[k][at - 1] == '.') p->announced[k][--at] = 0;
        at = cat(p->announced[k], at, sizeof p->announced[k], ":");
        cat_dec(p->announced[k], at, sizeof p->announced[k], (unsigned)p->port);
        k++;
    }
    for (i = 0; a && i < e->de_AddressCount && k < p->slots && k < 5; i++) {
        const struct DNSSDAddress *d = (const struct DNSSDAddress *)a + i;
        int b;
        if (d->da_Family != DNSSD_FAMILY_IPV4) continue;   /* IPv6 Host forms: not yet (ISSUE-0014) */
        if (!own_address(p, d->da_Bytes)) { p->refused++; continue; }
        at = 0;
        for (b = 0; b < 4; b++) {
            at = cat_dec(p->announced[k], at, sizeof p->announced[k], d->da_Bytes[b]);
            at = cat(p->announced[k], at, sizeof p->announced[k], b < 3 ? "." : ":");
        }
        cat_dec(p->announced[k], at, sizeof p->announced[k], (unsigned)p->port);
        k++;
    }
    p->hosts[k] = NULL;                                     /* terminate first: same task, but plain */
    for (i = 0; i < k; i++) p->hosts[i] = p->announced[i];
    for (i = k; i < p->slots; i++) p->hosts[i] = NULL;
    SAY("dnssd: announced under %d names and addresses\n", k);
}

static void lost(mcp_publish *p, LONG why)
{
    BASE(p);
    SAY("dnssd: publication ended (%ld), retrying\n", (long)why);
    p->registered = 0;
    p->lost++;
    if (p->rop) p->follows_ended++; /* goes with the session */
    p->rop = NULL;
    forget(p);                      /* nothing stale stays in the Host allowlist */
    if (p->session) DNSSD_CloseSession(p->session);
    p->session = p->op = NULL;
    p->retry_at = plat_ms(p->net) + RETRY_MS;
}

long mcp_publish_tick(void *v)
{
    mcp_publish *p = v;
    BASE(p);
    ULONG raw[512];
    struct DNSSDEvent *e = (struct DNSSDEvent *)raw;
    long left;

    while (p->session) {
        ULONG size = sizeof raw;
        LONG rc = DNSSD_ReadEvent(p->session, e, &size);
        if (rc == DNSSD_ERR_EMPTY) {
            /* Learn again every minute while registered: an address that went is taken away. */
            long since = (long)(int32_t)(plat_ms(p->net) - p->learned_at);
            if (!p->registered || !p->hosts || !p->instance[0]) return -1;
            if (since >= 60000) { learn(p, (const UBYTE *)p->instance, (ULONG)strlen(p->instance)); return 60000; }
            return 60000 - since;
        }
        if (rc == DNSSD_ERR_TOOSMALL) { lost(p, rc); break; }   /* not ours to expect */
        if (rc != DNSSD_OK) { lost(p, rc); break; }
        if (e->de_Kind == DNSSD_EVENT_RESOLVED && p->rop && e->de_Operation == p->rop_id) { announced(p, e); continue; }
        if (e->de_Kind == DNSSD_EVENT_END && p->rop_id && e->de_Operation == p->rop_id) {
            if (p->rop) p->follows_ended++;         /* ended by mdnsd; a cancelled one was counted already */
            p->rop = NULL;
            continue;
        }
        if (e->de_Kind == DNSSD_EVENT_REGISTERED) {
            p->registered = 1;
            p->registrations++;
            learn(p, e->de_Instance.dr_Size ? (const UBYTE *)e + e->de_Instance.dr_Offset : NULL, e->de_Instance.dr_Size);
            SAY("dnssd: registered as \"%.*s\"\n", (int)e->de_Instance.dr_Size, (char *)e + e->de_Instance.dr_Offset);
        }
        else if (e->de_Kind == DNSSD_EVENT_LOST ||
                 (e->de_Kind == DNSSD_EVENT_END && p->op && e->de_Operation == DNSSD_OperationID(p->op))) {
            lost(p, e->de_Result);
            break;
        }
    }
    left = (long)(int32_t)(p->retry_at - plat_ms(p->net));
    if (left > 0) return left;
    if (try_register(p) != DNSSD_OK) p->retry_at = plat_ms(p->net) + RETRY_MS;
    return p->session ? -1 : RETRY_MS;
}

void mcp_publish_start(mcp_publish *p, struct plat *net)
{
    size_t n = strlen(p->name), i;
#ifdef MCP_PUBLISH_IN_LIBRARY
    struct Library *DNSSDBase;
#endif
    p->net = net;
    for (i = 0; i < n; i++)
        if ((unsigned char)p->name[i] < 0x20 || p->name[i] == 0x7F) n = 0;
    if (n < 1 || n > 63) { SAY("dnssd: bad instance name\n"); return; }
    if (!p->tls && !p->plain) {
        p->plain_refused = 1;
        SAY("dnssd: not published: the endpoint is plaintext and an announcement leads to an https URL (PLAIN: trusted bench only)\n");
        return;
    }
    DNSSDBase = OpenLibrary(DNSSDNAME, DNSSD_VERSION);
    p->base = DNSSDBase;
    if (DNSSDBase) p->msgport = CreateMsgPort();
    if (!p->msgport) {
        SAY("dnssd: not available, continuing without it\n");
        mcp_publish_stop(p);
        return;
    }
    p->retry_at = plat_ms(p->net);
    plat_set_tick(p->net, 1UL << ((struct MsgPort *)p->msgport)->mp_SigBit, mcp_publish_tick, p);
}

void mcp_publish_stop(mcp_publish *p)
{
    struct Message *m;
#ifdef MCP_PUBLISH_IN_LIBRARY
    struct Library *DNSSDBase = (struct Library *)p->base;
#endif
    if (p->net) plat_set_tick(p->net, 0, NULL, NULL);
    if (p->session) DNSSD_CloseSession(p->session);
    p->session = p->op = NULL;
    if (p->msgport) {
        while ((m = GetMsg(p->msgport)) != NULL) (void)m;
        DeleteMsgPort(p->msgport);
    }
    p->msgport = NULL;
    if (DNSSDBase) CloseLibrary(DNSSDBase);
    DNSSDBase = NULL;
    p->base = NULL;
    p->registered = 0;
    if (p->rop) p->follows_ended++; /* went with the session */
    p->rop = NULL;
    forget(p);
}

/* The signals the publication waits for; 0 while it is not set up. */
unsigned long mcp_publish_mask(const mcp_publish *p)
{
    return p->msgport ? 1UL << ((struct MsgPort *)p->msgport)->mp_SigBit : 0;
}
#endif /* MCP_NO_DNSSD */
