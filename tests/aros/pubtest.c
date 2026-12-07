/* Publication fails at every call it makes, while the server runs: the server goes on, and
 * publishes later where that is possible. Bench only. */
#include "../../src/net/mcp_loop.h"
#include "../../src/app/mcp_publish.h"
#include <dnssd/dnssd.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/dnssd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int countdown = -1, hit;
static const char *what = "";
static int fail(const char *w) { if (countdown >= 0 && countdown-- == 0) { hit = 1; what = w; return 1; } return 0; }
extern struct Library *DNSSDBase;
static struct Library *r1(CONST_STRPTR n, ULONG v) { return OpenLibrary(n, v); }
static struct MsgPort *r2(void) { return CreateMsgPort(); }
static LONG r3(DNSSDSessionRef *s, struct MsgPort *p, struct TagItem *t) { return DNSSD_OpenSessionA(s, p, t); }
static LONG r4(DNSSDSessionRef s, CONST_STRPTR a, CONST_STRPTR b, UWORD c, DNSSDOperationRef *o, struct TagItem *t) { return DNSSD_RegisterA(s, a, b, c, o, t); }
static LONG r5(DNSSDSessionRef s, struct DNSSDEvent *e, ULONG *n) { return DNSSD_ReadEvent(s, e, n); }
#undef OpenLibrary
#undef CreateMsgPort
#undef DNSSD_OpenSessionA
#undef DNSSD_RegisterA
#undef DNSSD_ReadEvent
#define OpenLibrary(n, v) (fail("OpenLibrary") ? NULL : r1((CONST_STRPTR)(n), v))
#define CreateMsgPort() (fail("CreateMsgPort") ? NULL : r2())
#define DNSSD_OpenSessionA(s, p, t) (fail("OpenSession") ? DNSSD_ERR_NOMEM : r3(s, p, t))
#define DNSSD_RegisterA(s, a, b, c, o, t) (fail("Register") ? DNSSD_ERR_NOMEM : r4(s, a, b, c, o, t))
#define DNSSD_ReadEvent(s, e, n) (fail("ReadEvent") ? DNSSD_ERR_NOMEM : r5(s, e, n))
#include "../../src/app/mcp_publish.c"

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, "x");
    return 0;
}
static mcp_node sn[8];
static mcp_tool tool = { "hello", NULL, "x", "{\"type\":\"object\"}", sn, 8, 1, 1, hello, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server srv = { "s", "0", NULL, table, 1, 0, NULL, 0, NULL, 0 };
static plat net;
static mcp_publish pub;
static uint32_t end;
static int up, published;
static long (*inner)(void *);
static void *inner_arg;
static long tick2(void *v)
{
    long l = inner ? inner(inner_arg) : -1;
    (void)v;
    if (pub.session) published = 1;
    if ((int32_t)(plat_ms(&net) - end) >= 0) plat_stop(&net);
    return l < 0 || l > 200 ? 200 : l;
}
static void ready(void *v)
{
    (void)v;
    up = 1;
    mcp_publish_start(&pub, &net);
    inner = net.tick; inner_arg = net.tick_arg;
    plat_set_tick(&net, net.tick_mask, tick2, NULL);
    end = plat_ms(&net) + 8000;
}

int main(void)
{
    static const char *hosts[] = { "127.0.0.1:8772", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8772, { "/mcp", NULL, hosts, 0, NULL }, 1000, 1000, 1000, 0, 0, NULL, 0, 0, 0 };
    int k, bad = 0, n = 0;
    long m0 = 0, m1;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (mcp_server_add_tool(&srv, &tool)) return 20;
    for (k = -1; k < 8; k++) {
        mcp_loop *l;
        void *m = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
        int rc, want;
        memset(&pub, 0, sizeof pub);
        pub.name = "pubtest";
        pub.port = 8772;
        up = published = hit = 0; inner = NULL; what = "nothing";
        if (!plat_init(&net) || mcp_loop_init(m, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &l)) return 20;
        countdown = k;
        rc = mcp_loop_run(l, &net, ready, NULL);
        countdown = -1;
        mcp_publish_stop(&pub);
        plat_done(&net);
        FreeVec(m);
        want = !(hit && (!strcmp(what, "OpenLibrary") || !strcmp(what, "CreateMsgPort")));
        printf("%s fails: server %s, %s\n", what, up && rc == 0 ? "ran" : "FAILED", published ? "published" : "not published");
        if (!up || rc || (want && !published)) bad++;
        Delay(50);
        m1 = (long)AvailMem(MEMF_ANY);
        if (k > 1) printf("  memory %ld\n", m1 - m0);
        m0 = m1;
        n++;
        if (k >= 0 && !hit) break;
    }
    printf("publication: %d runs, %d failures\n", n, bad);
    return bad != 0;
}
