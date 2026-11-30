/* mcpserver - read-only MCP server for AROS (M1 prototype, plain HTTP).
 * Loopback unless LISTEN is given; no tool is exposed unless named. */
#include "../net/mcp_loop.h"
#include "mcp_publish.h"
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = "\0$VER: mcpserver 0.1 (30.11.2026)";

/* Names only, from the dos list in memory: no device is touched. */
static int list_volumes(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    struct DosList *dl;
    (void)u; (void)tok; (void)a; (void)n; (void)err;
    mcp_w_obj(w);
    mcp_w_key(w, "volumes");
    mcp_w_arr(w);
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) != NULL) {
        const char *s = AROS_BSTR_ADDR(dl->dol_Name);
        mcp_w_obj(w);
        mcp_w_key(w, "name");
        mcp_w_latin1(w, s, AROS_BSTR_strlen(dl->dol_Name));
        mcp_w_key(w, "mounted");
        mcp_w_bool(w, dl->dol_Task != NULL);
        mcp_w_obj_end(w);
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    mcp_w_arr_end(w);
    mcp_w_obj_end(w);
    return 0;
}

/* Cancellation probe; only for tests, never exposed unless asked for. */
static int test_sleep(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int64_t ms = 0;
    (void)u;
    mcp_json_int(a, mcp_json_get(a, n, "ms"), &ms);
    for (; ms > 0; ms -= 20) {
        if (tok->cancelled(tok->ctx)) { *err = "cancelled"; return 1; }
        Delay(1);
    }
    mcp_w_cstr(w, "slept");
    return 0;
}

static mcp_node sn[2][32];
static mcp_tool tools[] = {
    { "list_volumes", "List volumes", "Lists the DOS volumes known to this AROS system.",
      "{\"type\":\"object\",\"additionalProperties\":false}", sn[0], 32, 1, 0, list_volumes, NULL, { 0, 0, 0 } },
    { "test_sleep", NULL, "Waits; for testing cancellation.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
      sn[1], 32, 1, 0, test_sleep, NULL, { 0, 0, 0 } },
};
static mcp_tool *table[4];
static mcp_server server = { "aros-mcp", "0.1", "Read-only information about an AROS system.", table, 4, 0, NULL, 0, NULL };

#define TEMPLATE "EXPOSE/M,LISTEN/K,PORT/K/N,HOST/K,RUNMS/K/N,PUBLISH/K,SMALL/S"
enum { A_EXPOSE, A_LISTEN, A_PORT, A_HOST, A_RUNMS, A_PUBLISH, A_SMALL, A_COUNT };

static plat net;
static void ready(void *v) { if (v) mcp_publish_start(v, &net); }

int main(void)
{
    IPTR args[A_COUNT] = { 0 };
    struct RDArgs *rd = ReadArgs(TEMPLATE, args, NULL);
    const mcp_profile *prof;
    void *mem = NULL;
    mcp_loop *loop = NULL;
    mcp_loop_config cfg;
    const char *err = NULL, *hosts[5] = { 0 };
    char h[3][64];
    mcp_publish pub;
    unsigned long before, i;
    unsigned ip[4] = { 127, 0, 0, 1 };
    int rc = 20, port;

    if (!rd) { PrintFault(IoErr(), "mcpserver"); return 20; }
    port = args[A_PORT] ? (int)*(LONG *)args[A_PORT] : 8765;
    if (args[A_LISTEN] &&
        (sscanf((char *)args[A_LISTEN], "%u.%u.%u.%u", &ip[0], &ip[1], &ip[2], &ip[3]) != 4 ||
         ip[0] > 255 || ip[1] > 255 || ip[2] > 255 || ip[3] > 255))
        err = "bad LISTEN address";
    if (port < 1 || port > 65535) err = "bad PORT";
    for (i = 0; i < sizeof tools / sizeof *tools; i++) {
        char **e;
        for (e = (char **)args[A_EXPOSE]; e && *e; e++)
            if (!strcmp(*e, tools[i].name)) tools[i].exposed = 1;
        if (!err) err = mcp_server_add_tool(&server, &tools[i]);
    }
    before = AvailMem(MEMF_ANY);
    prof = args[A_SMALL] ? &mcp_profile_small : &mcp_profile_default;
    if (!err && !(mem = AllocVec(mcp_loop_size(prof), MEMF_ANY))) err = "no memory";
    if (!err && !plat_init(&net)) err = "no bsdsocket.library or signals";
    if (!err) {
        snprintf(h[0], sizeof h[0], "127.0.0.1:%d", port);
        snprintf(h[1], sizeof h[1], "localhost:%d", port);
        hosts[0] = h[0];
        hosts[1] = h[1];
        if (args[A_HOST]) {
            snprintf(h[2], sizeof h[2], "%.50s:%d", (char *)args[A_HOST], port);
            hosts[2] = h[2];
        }
        memset(&cfg, 0, sizeof cfg);
        cfg.ip = (uint32_t)ip[0] << 24 | ip[1] << 16 | ip[2] << 8 | ip[3];
        cfg.port = (uint16_t)port;
        cfg.http.path = "/mcp";
        cfg.http.hosts = hosts;
        cfg.read_ms = cfg.write_ms = 10000;
        cfg.run_ms = args[A_RUNMS] ? *(LONG *)args[A_RUNMS] : 30000;
        cfg.rate = 50;
        cfg.burst = 100;
        memset(&pub, 0, sizeof pub);
        pub.name = (const char *)args[A_PUBLISH];
        pub.port = port;
        err = mcp_loop_init(mem, mcp_loop_size(prof), prof, &cfg, &server, &loop);
        if (!err) rc = mcp_loop_run(loop, &net, ready, args[A_PUBLISH] ? &pub : NULL);
        mcp_publish_stop(&pub);
        plat_done(&net);
        if (err) rc = 20;
        else if (rc == -1) err = "cannot listen or start workers";
        else printf("stopped rc %d: accepted %lu done %lu cancelled %lu timeout %lu refused %lu\n", rc,
                    loop->n_accepted, loop->n_done, loop->n_cancelled, loop->n_timeout, loop->n_refused);
    }
    if (mem) FreeVec(mem);
    if (!err) printf("memory before %lu after %lu\n", before, (unsigned long)AvailMem(MEMF_ANY));
    if (err) printf("mcpserver: %s\n", err);
    FreeArgs(rd);
    return rc ? 20 : 0;
}
