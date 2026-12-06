/* mcpcamd [PORT] - CAMD clusters as a read-only MCP tool; see README.md. */
#include "../../../src/net/mcp_loop.h"
#include <midi/camd.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/camd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = "\0$VER: mcpcamd 0.1 (30.11.2026)";
struct Library *CamdBase;
static plat net;

static int list_clusters(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    struct MidiCluster *c = NULL;
    int64_t offset = 0, limit = 32, i = 0;
    int v;
    APTR lock;
    (void)u; (void)tok; (void)err;
    if ((v = mcp_json_get(a, n, "offset")) >= 0) mcp_json_int(a, v, &offset);
    if ((v = mcp_json_get(a, n, "limit")) >= 0) mcp_json_int(a, v, &limit);
    mcp_w_obj(w);
    mcp_w_key(w, "clusters");
    mcp_w_arr(w);
    lock = LockCAMD(CD_Linkages);
    while ((c = NextCluster(c)) != NULL) {
        const char *s = (const char *)c->mcl_Node.ln_Name;
        if (i++ < offset || i > offset + limit) continue;
        mcp_w_obj(w);
        mcp_w_key(w, "name");
        mcp_w_latin1(w, s ? s : "", s ? strlen(s) : 0);
        mcp_w_key(w, "participants");
        mcp_w_int(w, c->mcl_Participants);
        mcp_w_key(w, "has_receivers");
        mcp_w_bool(w, !IsListEmpty(&c->mcl_Receivers));
        mcp_w_key(w, "has_senders");
        mcp_w_bool(w, !IsListEmpty(&c->mcl_Senders));
        mcp_w_obj_end(w);
    }
    UnlockCAMD(lock);
    mcp_w_arr_end(w);
    mcp_w_key(w, "total");
    mcp_w_int(w, i);
    mcp_w_obj_end(w);
    return 0;
}

static mcp_node sn[48];
static mcp_tool tool = { "list_midi_clusters", "MIDI clusters",
    "Lists the CAMD MIDI clusters of this AROS system, a page at a time; total is the number of clusters.",
    "{\"type\":\"object\",\"properties\":{\"offset\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":100000},"
    "\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":48}},\"additionalProperties\":false}", sn, 48, 1, 1, list_clusters, NULL, { 0, 0, 0 } };
static mcp_tool *table[1];
static mcp_server server = { "aros-mcp-camd", "0.1", NULL, table, 1, 0, NULL, 0, NULL, 0 };

int main(int argc, char **argv)
{
    int port = argc > 1 ? atoi(argv[1]) : 8766, rc = 20;
    char h1[32], h2[32];
    const char *hosts[3] = { h1, h2, NULL }, *err;
    mcp_loop_config cfg;
    mcp_loop *loop;
    void *mem;

    err = port < 1 || port > 65535 ? "bad port" : mcp_server_add_tool(&server, &tool);
    if (err) { printf("mcpcamd: %s\n", err); return 20; }
    CamdBase = OpenLibrary("camd.library", 36);
    if (!CamdBase) { printf("mcpcamd: no camd.library\n"); return 20; }
    mem = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    if (!mem) printf("mcpcamd: no memory\n");
    else if (!plat_init(&net)) printf("mcpcamd: no bsdsocket.library\n");
    else {
        snprintf(h1, sizeof h1, "127.0.0.1:%d", port);
        snprintf(h2, sizeof h2, "localhost:%d", port);
        memset(&cfg, 0, sizeof cfg);
        cfg.ip = 0x7F000001u;
        cfg.port = (uint16_t)port;
        cfg.http.path = "/mcp";
        cfg.http.hosts = hosts;
        cfg.read_ms = cfg.write_ms = 10000;
        cfg.run_ms = 10000;
        cfg.rate = 20;
        cfg.burst = 40;
        err = mcp_loop_init(mem, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &server, &loop);
        rc = err ? -1 : mcp_loop_run(loop, &net, NULL, NULL);
        if (err) printf("mcpcamd: %s\n", err);
        printf("stopped rc %d\n", rc);
        plat_done(&net);
    }
    if (mem) FreeVec(mem);
    CloseLibrary(CamdBase);
    return rc ? 20 : 0;
}
