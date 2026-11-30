/* provhost MODE WHICH PORT [REXXPORT] - one endpoint for providers that do not know how they
 * are hosted. MODE C: linked in, each in its process; D: loaded from C:camdprov, C:rexxprov.
 * WHICH camd, rexx or both; one of them alone is model A. Ctrl-D unloads (closes) the
 * providers, Ctrl-E brings them back, Ctrl-C ends. Bench only. */
#include "../../../src/net/mcp_loop.h"
#include "../../../src/core/mcp_host.h"
#include "../../aros/modapi.h"
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const mod_info *camd_provider(const mod_api *), *rexx_provider(const mod_api *);

#define NPROV 2
#define NCALLS 3
#define BUF 1024
static struct { const char *name, *file; mod_entry_fn entry; } kind[NPROV] = {
    { "camd", "C:camdprov", camd_provider }, { "rexx", "C:rexxprov", rexx_provider },
};
static struct {
    mcp_session s;
    mcp_pcall calls[NCALLS];
    char buf[NCALLS][BUF];
    const mod_info *mod;
    BPTR seg;
    int used, running, closing;
} pr[NPROV];
static mcp_session *sessions[NPROV] = { &pr[0].s, &pr[1].s };
static mcp_account accounts[2] = { { 8192, 4096, 4096, 0, 0, 0, 0 }, { 8192, 4096, 4096, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 8192, 8192, 0, 0, accounts, 2 };
static mcp_host host;
static mcp_loop *loop;
static plat net;
static mod_api api;
static int loaded;
static int assign(void *ctx, const mcp_session *s, const void *ev) { (void)ctx; (void)ev; return s == sessions[1]; }

static void bring(int i)
{
    const char *e;
    if (pr[i].running || !pr[i].used) return;
    if (loaded) {
        pr[i].seg = LoadSeg((CONST_STRPTR)kind[i].file);
        if (!pr[i].seg) { printf("%s: cannot load\n", kind[i].name); return; }
        pr[i].mod = ((mod_entry_fn)((BPTR *)BADDR(pr[i].seg) + 1))(&api);
    } else pr[i].mod = kind[i].entry(&api);
    pr[i].s.tools = pr[i].mod->tools;
    pr[i].s.ntools = pr[i].mod->ntools;
    pr[i].s.wake = pr[i].mod->wake;
    e = mcp_host_open(&host, &pr[i].s, NULL);
    printf("%s: open %s\n", kind[i].name, e ? e : "ok");
    pr[i].running = 1;
    pr[i].closing = 0;
    if (!e && pr[i].mod->start(&pr[i].s, pr[i].s.gen)) return;
    if (!e) mcp_prov_gone(&pr[i].s, 1);
    if (pr[i].seg) UnLoadSeg(pr[i].seg);
    pr[i].seg = 0; pr[i].running = 0;
}

static void ask(int i)
{
    if (!pr[i].running || pr[i].closing) return;
    pr[i].closing = 1;
    printf("%s: asked to end, %d held, %d lent\n", kind[i].name, pr[i].mod->counts[2], pr[i].s.lent);
    pr[i].mod->stop();
}

/* Safe when no task runs its code, nothing is lent and no listing holds its tools. */
static void reap(int i)
{
    if (!pr[i].closing || !pr[i].mod->ended() || mcp_prov_pinned(&pr[i].s)) return;
    printf("%s: ended; gave up %d, late %d%s\n", kind[i].name, pr[i].mod->counts[0], pr[i].mod->counts[1], pr[i].seg ? "; unloaded" : "");
    if (pr[i].seg) UnLoadSeg(pr[i].seg);
    pr[i].seg = 0; pr[i].mod = 0; pr[i].running = pr[i].closing = 0;
}

static long tick(void *v)
{
    ULONG s = SetSignal(0, SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E);
    int i;
    (void)v;
    for (i = 0; i < NPROV; i++) {
        if (s & SIGBREAKF_CTRL_D) ask(i);
        reap(i);
        if (s & SIGBREAKF_CTRL_E) bring(i);
    }
    return 50;
}
static void ready(void *v)
{
    int i;
    (void)v;
    for (i = 0; i < NPROV; i++) bring(i);
    plat_set_tick(&net, 0, tick, NULL);
}

static mcp_tool *table[1];
static mcp_server srv = { "provhost", "0", NULL, table, 1, 0, NULL, 0, NULL };

int main(int argc, char **argv)
{
    char h[32];
    const char *hosts[] = { h, NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8768, { "/mcp", NULL, hosts, 0 }, 5000, 4000, 5000, 0, 0 };
    const char *which = argc > 2 ? argv[2] : "both";
    void *mem;
    int i, k, rc, waited;
    loaded = argc > 1 && argv[1][0] == 'D';
    if (argc > 3) cfg.port = (uint16_t)atoi(argv[3]);
    sprintf(h, "127.0.0.1:%d", cfg.port);
    setvbuf(stdout, NULL, _IONBF, 0);
    api.sysbase = SysBase; api.dosbase = DOSBase;
    api.take = mcp_prov_take; api.answer = mcp_prov_answer; api.close = mcp_prov_close; api.over = mcp_prov_over; api.wanted = mcp_prov_wanted;
    api.arg = argc > 4 ? argv[4] : "TWOHOST";
    mem = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    if (!mem || !plat_init(&net)) return 20;
    if (mcp_loop_init(mem, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &loop)) return 20;
    for (i = 0; i < NPROV; i++) {
        pr[i].used = !strcmp(which, "both") || !strcmp(which, kind[i].name);
        for (k = 0; k < NCALLS; k++) { pr[i].calls[k].buf = pr[i].buf[k]; pr[i].calls[k].cap = BUF; }
        pr[i].s.name = kind[i].name; pr[i].s.ledger = &ledger; pr[i].s.block = 4000; pr[i].s.calls = pr[i].calls; pr[i].s.ncalls = NCALLS;
        pr[i].s.max_quarantine = 2; pr[i].s.max_failures = 3;
    }
    mcp_host_init(&host, &srv, sessions, NPROV, &loop->pool);
    host.page = mcp_profile_default.out - MCP_LIST_HEAD;
    host.run_ms = (uint32_t)cfg.run_ms;
    host.assign = assign;
    rc = mcp_loop_run(loop, &net, ready, NULL);
    printf("loop ended rc %d: done %lu cancelled %lu timeout %lu\n", rc, loop->n_done, loop->n_cancelled, loop->n_timeout);
    /* A provider that cannot end keeps this program, its code and its memory. Ending anyway
     * would let an application write into memory that is somebody else's by then. */
    for (i = 0; i < NPROV; i++) ask(i);
    for (waited = 0; pr[0].running || pr[1].running; waited++) {
        for (i = 0; i < NPROV; i++) reap(i);
        if (waited == 50) printf("waiting for: %s%s\n", pr[0].running ? "camd " : "", pr[1].running ? "rexx" : "");
        Delay(5);
    }
    printf("host done %d; strikes %d %d\n", mcp_host_done(&host), accounts[0].strikes, accounts[1].strikes);
    plat_done(&net);
    FreeVec(mem);
    return rc != 0;
}
