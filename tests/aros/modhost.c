/* Model D with deferred answers, and two endpoints in one program. The first endpoint
 * (port 8768) loads C:modasync and unloads it when told; the second (8769, small
 * profile) runs in a process of its own. Bench only. */
#include "../../src/net/mcp_loop.h"
#include "../../src/core/mcp_host.h"
#include "modapi.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static int say(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, u);
    return 0;
}
static volatile int want_load, want_unload;
static int flag(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)t; (void)a; (void)n; (void)e;
    *(volatile int *)u = 1;
    mcp_w_cstr(w, "ok");
    return 0;
}
static mcp_node sn[4][16];
static mcp_tool t1[3] = {
    { "load", 0, "x", "{\"type\":\"object\"}", sn[0], 16, 0, 1, flag, (void *)&want_load, { 0, 0, 0 } },
    { "unload", 0, "x", "{\"type\":\"object\"}", sn[1], 16, 0, 1, flag, (void *)&want_unload, { 0, 0, 0 } },
    { "one", 0, "x", "{\"type\":\"object\"}", sn[2], 16, 1, 1, say, "first endpoint", { 0, 0, 0 } },
};
static mcp_tool t2 = { "two", 0, "x", "{\"type\":\"object\"}", sn[3], 16, 1, 1, say, "second endpoint", { 0, 0, 0 } };
static mcp_tool *tab1[3], *tab2[1];
static mcp_server s1 = { "one", "0", 0, tab1, 3, 0, 0, 0, 0 }, s2 = { "two", "0", 0, tab2, 1, 0, 0, 0, 0 };
static plat p1, p2;
static mcp_loop *l1, *l2;
static void *m1, *m2;
static volatile int second_done, second_rc = 99;
static volatile int second_up;

static mcp_session sess;
static mcp_session *sessions[1] = { &sess };
static mcp_pcall calls[4];
static char buf[4][512];
static mcp_account accounts[1] = { { 4096, 0, 4096, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 4096, 4096, 0, 0, accounts, 1 };
static mcp_host host;
static BPTR seg;
static const mod_info *mod;
static mod_api api;
static int unloading, cycles;

static void load(void)
{
    const char *e;
    if (seg) return;
    seg = LoadSeg((CONST_STRPTR)"C:modasync");
    if (!seg) { printf("load failed\n"); return; }
    mod = ((mod_entry_fn)((BPTR *)BADDR(seg) + 1))(&api);
    sess.tools = mod->tools;
    sess.ntools = mod->ntools;
    sess.wake = mod->wake;
    e = mcp_host_open(&host, &sess, NULL);
    if (!e) mod->start(&sess, sess.gen);
    printf("loaded: %s\n", e ? e : "ok");
}

static long tick(void *v)
{
    (void)v;
    if (want_load) { want_load = 0; load(); }
    if (want_unload && seg) {
        want_unload = 0;
        printf("unload asked: lent %d, pinned %d\n", sess.lent, mcp_prov_pinned(&sess));
        unloading = 1;
        mod->stop();
    }
    /* Safe when no task runs its code, nothing is lent and no listing holds its tools. */
    if (unloading && mod->ended() && !mcp_prov_pinned(&sess)) {
        UnLoadSeg(seg);
        seg = 0;
        mod = 0;
        unloading = 0;
        printf("unloaded %d, memory %lu\n", ++cycles, (unsigned long)AvailMem(MEMF_ANY));
    }
    return 50;
}
static void ready1(void *v) { (void)v; plat_set_tick(&p1, 0, tick, 0); load(); }
static void ready2(void *v) { (void)v; second_up = 1; }

static void second(void)
{
    static const char *hosts[] = { "127.0.0.1:8769", 0 };
    mcp_loop_config cfg = { 0x7F000001u, 8769, { "/mcp", 0, hosts, 0, NULL }, 5000, 3000, 5000, 0, 0, NULL, 0, 0, 0 };
    const char *e;
    if (plat_init(&p2)) {
        e = mcp_loop_init(m2, mcp_loop_size(&mcp_profile_small), &mcp_profile_small, &cfg, &s2, &l2);
        second_rc = e ? -3 : mcp_loop_run(l2, &p2, ready2, 0);
        plat_done(&p2);
    }
    Forbid();
    second_done = 1;
}

int main(void)
{
    static const char *hosts[] = { "127.0.0.1:8768", 0 };
    mcp_loop_config cfg = { 0x7F000001u, 8768, { "/mcp", 0, hosts, 0, NULL }, 5000, 3000, 5000, 0, 0, NULL, 0, 0, 0 };
    struct TagItem t[] = { { NP_Entry, (IPTR)second }, { NP_Name, (IPTR)"endpoint two" }, { NP_StackSize, 32768 }, { TAG_DONE, 0 } };
    int i, rc;
    setvbuf(stdout, NULL, _IONBF, 0);
    api.sysbase = SysBase;
    api.dosbase = DOSBase;
    api.take = mcp_prov_take;
    api.answer = mcp_prov_answer;
    api.close = mcp_prov_close;
    api.over = mcp_prov_over;
    m1 = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    m2 = AllocVec(mcp_loop_size(&mcp_profile_small), MEMF_ANY);
    for (i = 0; i < 3; i++) if (mcp_server_add_tool(&s1, &t1[i])) return 20;
    if (!m1 || !m2 || mcp_server_add_tool(&s2, &t2) || !plat_init(&p1)) return 20;
    if (mcp_loop_init(m1, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &s1, &l1)) return 20;
    for (i = 0; i < 4; i++) { calls[i].buf = buf[i]; calls[i].cap = sizeof buf[i]; }
    sess.name = "module"; sess.calls = calls; sess.ncalls = 4; sess.max_quarantine = 4; sess.max_failures = 9; sess.ledger = &ledger; sess.block = 3000;
    mcp_host_init(&host, &s1, sessions, 1, &l1->pool);
    printf("blocks: %lu and %lu bytes\n", (unsigned long)mcp_loop_size(&mcp_profile_default), (unsigned long)mcp_loop_size(&mcp_profile_small));
    if (!CreateNewProc(t)) return 20;
    rc = mcp_loop_run(l1, &p1, ready1, 0);
    if (seg) {
        mod->stop();
        for (i = 0; i < 200 && (!mod->ended() || mcp_prov_pinned(&sess)); i++) Delay(2);
        if (mod->ended() && !mcp_prov_pinned(&sess)) UnLoadSeg(seg);
        else printf("module kept: still in use\n");
    }
    plat_stop(&p2);
    for (i = 0; i < 300; i++) { int d; Forbid(); d = second_done; Permit(); if (d) break; Delay(2); }
    plat_done(&p1);
    printf("one: accepted %lu refused %lu done %lu cancelled %lu timeout %lu gone %lu\n", l1->n_accepted, l1->n_refused, l1->n_done, l1->n_cancelled, l1->n_timeout, l1->n_gone);
    for (i = 0; i < l1->prof.conns; i++) printf("conn %d state %d\n", i, l1->conns[i].state);
    printf("first rc %d, second up %d rc %d\n", rc, second_up, second_rc);
    FreeVec(m1);
    FreeVec(m2);
    return 0;
}
