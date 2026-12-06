/* ocabridge (host): the OpenCode bridge on POSIX, for tests under ASan and TSAN. The caller is the
 * linked client (mcp_run_call, the run mcp.library wraps), with the library's effect decision.
 * Events are printed as JSON lines.
 *
 *   ocabridge ENGINE_IP:PORT NAME NATIVE_IP:PORT TOOLS [DIR]
 *   env: OPENCODE_PASSWORD, OCA_ERA (auto|modern|legacy, default legacy), OCA_TIMEOUT_MS (35000),
 *        OCA_MAX_CONNECTS (0: forever), OCA_SECONDS (run that long, then quit; 0: until SIGINT),
 *        OCA_CMD (a file polled every 100 ms: "cancel N", "drop", "quit", one per line, consumed)
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "oca_bridge.h"
#include "../../src/net/mcp_call.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct oca_caller {
    plat p;
    mcp_peer peer;
    mcp_era era;
    long timeout;
    uint32_t ip;
    uint16_t port;
    char host[32], path[64];
    char req[16384], ans[OCA_ANSWER_MAX + 4096], lst[65536];
    mcp_node nodes[4096], lnodes[4096];
};

oca_caller *oca_caller_new(const oca_cfg *cfg, int index, const char **why)
{
    oca_caller *c = calloc(1, sizeof *c);
    (void)index;
    if (!c) { *why = "no memory"; return NULL; }
    snprintf(c->host, sizeof c->host, "%u.%u.%u.%u:%u", (unsigned)(cfg->native_ip >> 24), (unsigned)(cfg->native_ip >> 16 & 255),
             (unsigned)(cfg->native_ip >> 8 & 255), (unsigned)(cfg->native_ip & 255), (unsigned)cfg->native_port);
    snprintf(c->path, sizeof c->path, "%s", cfg->native_path ? cfg->native_path : "/mcp");
    c->peer.name = "aros-mcp-bridge";
    c->peer.version = "0.1";
    c->peer.host = c->host;
    c->peer.path = c->path;
    c->era.mode = cfg->era == 0 ? MCP_ERA_UNKNOWN : cfg->era == 1 ? MCP_ERA_MODERN : MCP_ERA_LEGACY;
    c->timeout = cfg->call_timeout_ms;
    c->ip = cfg->native_ip;
    c->port = cfg->native_port;
    return c;
}

void oca_caller_free(oca_caller *c) { free(c); }
int oca_caller_arm(oca_caller *c) { return plat_init(&c->p) ? 0 : -1; }
void oca_caller_cancel(oca_caller *c) { plat_stop(&c->p); }
void oca_caller_disarm(oca_caller *c) { plat_done(&c->p); }

/* As mcp.library's call_run decides. */
static int outcome(int rc)
{
    switch (rc) {
    case MCP_CALL_OK: return OCA_R_OK;
    case MCP_CALL_CONNECT: return OCA_R_CONNECT;
    case MCP_CALL_TIMEOUT: return OCA_R_TIMEOUT;
    case MCP_CALL_BREAK: return OCA_R_CANCELLED;
    case MCP_CALL_LIMIT: return OCA_R_LIMIT;
    case MCP_CALL_SEND: case MCP_CALL_CLOSED: return OCA_R_CLOSED;
    case MCP_CALL_TLS: return OCA_R_TLS;
    case MCP_CALL_REJECTED: return OCA_R_REJECTED;
    case MCP_CALL_BADARGS: return OCA_R_BADARGS;
    case MCP_CALL_STALE: return OCA_R_STALE;
    case MCP_CALL_ERA: return OCA_R_ERA;
    }
    return OCA_R_PROTOCOL;
}

void oca_caller_run(oca_caller *c, const char *method, const char *tool, const char *args, char *buf, size_t cap,
                    oca_result *res)
{
    mcp_run r;
    int rc;
    memset(&r, 0, sizeof r);
    r.p = &c->p;
    r.ip = c->ip;
    r.port = c->port;
    r.peer = &c->peer;
    r.era = &c->era;
    r.timeout = c->timeout;
    r.req = c->req; r.reqcap = sizeof c->req;
    r.ans = c->ans; r.anscap = sizeof c->ans; r.nodes = c->nodes; r.ncap = 4096;
    r.lst = c->lst; r.lstcap = sizeof c->lst; r.lnodes = c->lnodes; r.lncap = 4096;
    rc = mcp_run_call(&r, method, tool, args);
    res->len = 0;
    res->kind = OCA_K_NONE;
    if (rc == MCP_CALL_REJECTED || rc == MCP_CALL_BADARGS || rc == MCP_CALL_STALE || rc == MCP_CALL_ERA) {
        res->outcome = outcome(rc); res->effect = OCA_F_NONE;
    } else if (rc == MCP_CALL_OK && r.kind == MCP_C_INVALID) {
        res->outcome = OCA_R_PROTOCOL; res->effect = OCA_F_UNKNOWN;
    } else if (rc == MCP_CALL_OK) {
        mcp_span s = mcp_json_raw(&r.doc, r.node);
        res->outcome = OCA_R_OK; res->effect = OCA_F_DONE;
        if (s.n < cap) {
            memcpy(buf, s.p, s.n);
            buf[s.n] = 0;
            res->len = s.n;
            res->kind = r.kind == MCP_C_RESULT ? OCA_K_RESULT : OCA_K_ERROR;
        } else { res->outcome = OCA_R_LIMIT; res->effect = OCA_F_UNKNOWN; }
    } else {
        res->outcome = outcome(rc);
        res->effect = !r.sent || rc == MCP_CALL_CONNECT || rc == MCP_CALL_TLS ? OCA_F_NONE : OCA_F_UNKNOWN;
    }
}

/* ---- the program ---- */

static pthread_mutex_t out_mu = PTHREAD_MUTEX_INITIALIZER;
static void jstr(const char *s)
{
    putchar('"');
    for (; s && *s; s++) {
        if (*s == '"' || *s == '\\') { putchar('\\'); putchar(*s); }
        else if ((unsigned char)*s < 0x20) printf("\\u%04x", *s);
        else putchar(*s);
    }
    putchar('"');
}

static void event(void *ctx, const oca_event *e)
{
    static const char *const kinds[] = { "state", "catalog", "call", "end", "note" };
    (void)ctx;
    pthread_mutex_lock(&out_mu);
    printf("{\"ev\":\"%s\",\"gen\":%u,\"slot\":%d", kinds[e->kind], e->gen, e->slot);
    if (e->kind == OCA_EV_END)
        printf(",\"outcome\":\"%s\",\"effect\":\"%s\",\"delivered\":%d,\"ms\":%lu", oca_outcome_name(e->outcome),
               e->effect == OCA_F_NONE ? "none" : e->effect == OCA_F_UNKNOWN ? "unknown" : "done", e->delivered, (unsigned long)e->ms);
    if (e->tool) { printf(",\"tool\":"); jstr(e->tool); }
    if (e->id) { printf(",\"id\":"); jstr(e->id); }
    if (e->session && *e->session) { printf(",\"session\":"); jstr(e->session); }
    if (e->text) { printf(",\"text\":"); jstr(e->text); }
    printf("}\n");
    fflush(stdout);
    pthread_mutex_unlock(&out_mu);
}

static oca_bridge *B;
static int stop_poll;                /* atomic */

static void *poller(void *arg)
{
    const char *cmd = getenv("OCA_CMD");
    long secs = getenv("OCA_SECONDS") ? atol(getenv("OCA_SECONDS")) : 0, ticks = 0;
    (void)arg;
    while (!__atomic_load_n(&stop_poll, __ATOMIC_ACQUIRE)) {
        usleep(100000);
        ticks++;
        if (secs && ticks >= secs * 10) { oca_bridge_quit(B); break; }
        if (cmd) {
            FILE *f = fopen(cmd, "r");
            char line[64];
            if (!f) continue;
            while (fgets(line, sizeof line, f)) {
                int n;
                if (sscanf(line, "cancel %d", &n) == 1) oca_bridge_cancel(B, n);
                else if (!strncmp(line, "drop", 4)) oca_bridge_drop(B);
                else if (!strncmp(line, "quit", 4)) oca_bridge_quit(B);
            }
            fclose(f);
            unlink(cmd);
        }
    }
    return NULL;
}

static void on_int(int s) { (void)s; if (B) { __atomic_store_n(&B->quit, 1, __ATOMIC_RELEASE); if (__atomic_load_n(&B->up, __ATOMIC_ACQUIRE)) plat_stop(&B->net); } }   /* async-signal-safe: a flag and a pipe write */

static int addr(const char *s, uint32_t *ip, uint16_t *port)
{
    unsigned a, b, c, d, p;
    if (sscanf(s, "%u.%u.%u.%u:%u", &a, &b, &c, &d, &p) != 5 || a > 255 || b > 255 || c > 255 || d > 255 || p > 65535) return -1;
    *ip = (uint32_t)a << 24 | (uint32_t)b << 16 | (uint32_t)c << 8 | d;
    *port = (uint16_t)p;
    return 0;
}

int main(int argc, char **argv)
{
    oca_cfg cfg;
    pthread_t th;
    const char *era = getenv("OCA_ERA");
    int rc;
    memset(&cfg, 0, sizeof cfg);
    if (argc < 5 || addr(argv[1], &cfg.engine_ip, &cfg.engine_port) || addr(argv[3], &cfg.native_ip, &cfg.native_port)) {
        fprintf(stderr, "usage: ocabridge ENGINE_IP:PORT NAME NATIVE_IP:PORT TOOLS [DIR]\n");
        return 2;
    }
    cfg.name = argv[2];
    cfg.tools = argv[4];
    cfg.dir = argc > 5 ? argv[5] : NULL;
    cfg.password = getenv("OPENCODE_PASSWORD");
    cfg.native_path = "/mcp";
    cfg.era = !era ? 2 : !strcmp(era, "auto") ? 0 : !strcmp(era, "modern") ? 1 : 2;
    cfg.call_timeout_ms = getenv("OCA_TIMEOUT_MS") ? atol(getenv("OCA_TIMEOUT_MS")) : 35000;
    cfg.max_connects = getenv("OCA_MAX_CONNECTS") ? atoi(getenv("OCA_MAX_CONNECTS")) : 0;
    cfg.event = event;
    if (!(B = calloc(1, sizeof *B))) return 1;
    signal(SIGINT, on_int);
    signal(SIGPIPE, SIG_IGN);
    pthread_create(&th, NULL, poller, NULL);
    rc = oca_bridge_run(B, &cfg);
    __atomic_store_n(&stop_poll, 1, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    printf("{\"ev\":\"exit\",\"rc\":%d,\"calls\":%lu,\"answered\":%lu,\"cancelled\":%lu,\"undeliverable\":%lu,\"busy\":%lu,\"malformed\":%lu,\"connects\":%lu}\n",
           rc, B->core.calls, B->core.answered, B->core.cancelled, B->core.undeliverable, B->core.busy, B->core.malformed, B->connects);
    free(B);
    return rc ? 1 : 0;
}
