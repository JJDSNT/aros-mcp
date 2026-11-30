#include "mcp_publish.h"
#include "../net/plat.h"
#include "../core/mcp_server.h"
#include <dnssd/dnssd.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <proto/dnssd.h>
#include <stdio.h>
#include <string.h>

struct Library *DNSSDBase;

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
    printf("dnssd: publication ended (%ld), retrying\n", (long)why);
    if (p->session) DNSSD_CloseSession(p->session);
    p->session = p->op = NULL;
    p->retry_at = plat_ms(p->net) + RETRY_MS;
}

static long tick(void *v)
{
    mcp_publish *p = v;
    ULONG raw[512];
    struct DNSSDEvent *e = (struct DNSSDEvent *)raw;
    long left;

    while (p->session) {
        ULONG size = sizeof raw;
        LONG rc = DNSSD_ReadEvent(p->session, e, &size);
        if (rc == DNSSD_ERR_EMPTY) return -1;
        if (rc == DNSSD_ERR_TOOSMALL) { lost(p, rc); break; }   /* not ours to expect */
        if (rc != DNSSD_OK) { lost(p, rc); break; }
        if (e->de_Kind == DNSSD_EVENT_REGISTERED)
            printf("dnssd: registered as \"%.*s\"\n", (int)e->de_Instance.dr_Size, (char *)e + e->de_Instance.dr_Offset);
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
    p->net = net;
    for (i = 0; i < n; i++)
        if ((unsigned char)p->name[i] < 0x20 || p->name[i] == 0x7F) n = 0;
    if (n < 1 || n > 63) { printf("dnssd: bad instance name\n"); return; }
    DNSSDBase = OpenLibrary(DNSSDNAME, DNSSD_VERSION);
    if (DNSSDBase) p->msgport = CreateMsgPort();
    if (!p->msgport) {
        printf("dnssd: not available, continuing without it\n");
        mcp_publish_stop(p);
        return;
    }
    p->retry_at = plat_ms(p->net);
    plat_set_tick(p->net, 1UL << ((struct MsgPort *)p->msgport)->mp_SigBit, tick, p);
}

void mcp_publish_stop(mcp_publish *p)
{
    struct Message *m;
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
}
