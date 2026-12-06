/* DNS-SD publication of an endpoint through dnssd.library (M3, ISSUE-0014). One source for the
 * linked programs and for mcp.library: built with MCP_PUBLISH_IN_LIBRARY, the library base is the
 * publication's own (no global, several endpoints at once), nothing is printed, and what happened
 * is kept in the structure (registered, lost). DNS-SD stays dnssd.library's and mdnsd's. */
#include "mcp_publish.h"
#include "../net/plat.h"
#include "../core/mcp_server.h"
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

static void lost(mcp_publish *p, LONG why)
{
    BASE(p);
    SAY("dnssd: publication ended (%ld), retrying\n", (long)why);
    p->registered = 0;
    p->lost++;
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
        if (rc == DNSSD_ERR_EMPTY) return -1;
        if (rc == DNSSD_ERR_TOOSMALL) { lost(p, rc); break; }   /* not ours to expect */
        if (rc != DNSSD_OK) { lost(p, rc); break; }
        if (e->de_Kind == DNSSD_EVENT_REGISTERED) {
            p->registered = 1;
            p->registrations++;
            SAY("dnssd: registered as \"%.*s\"\n", (int)e->de_Instance.dr_Size, (char *)e + e->de_Instance.dr_Offset);
        }
        else if (e->de_Kind == DNSSD_EVENT_END || e->de_Kind == DNSSD_EVENT_LOST) {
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
}

/* The signals the publication waits for; 0 while it is not set up. */
unsigned long mcp_publish_mask(const mcp_publish *p)
{
    return p->msgport ? 1UL << ((struct MsgPort *)p->msgport)->mp_SigBit : 0;
}
