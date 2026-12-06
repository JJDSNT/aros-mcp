/* ocabridge (host): the OpenCode bridge on POSIX, for the benches under ASan/UBSan and TSAN: the
 * same bridge as on AROS (oca_core, oca_bridge, oca_link over the port's oc_ws), with the host
 * caller. Events are printed as JSON lines.
 *
 *   ocabridge ENGINE NAME NATIVE_IP:PORT TOOLS [DIR]          ENGINE: http://host:port (or host:port)
 *   env: OPENCODE_PASSWORD, OCA_ERA (auto|modern|legacy, default legacy), OCA_TIMEOUT_MS (35000),
 *        OCA_MAX_CONNECTS (0: forever), OCA_SECONDS (run that long, then quit; 0: until SIGINT),
 *        OCA_CMD (a file polled every 100 ms: "cancel N", "drop", "quit", one per line, consumed)
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "oca_bridge.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
    static const char *const kinds[] = { "state", "catalog", "call", "end", "note", "refused" };
    (void)ctx;
    pthread_mutex_lock(&out_mu);
    printf("{\"ev\":\"%s\",\"gen\":%u,\"slot\":%d", kinds[e->kind], e->gen, e->slot);
    if (e->kind == OCA_EV_END)
        printf(",\"outcome\":\"%s\",\"effect\":\"%s\",\"delivered\":%d,\"ms\":%lu", oca_outcome_name(e->outcome),
               e->effect == OCA_F_NONE ? "none" : e->effect == OCA_F_UNKNOWN ? "unknown" : "done", e->delivered, (unsigned long)e->ms);
    if (e->kind == OCA_EV_REFUSED)
        printf(",\"reason\":\"%s\",\"outcome\":\"%s\",\"effect\":\"%s\",\"occupied\":%d", e->reason ? e->reason : "",
               oca_outcome_name(e->outcome), e->effect == OCA_F_NONE ? "none" : "unknown", e->occupied);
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

static char engine[200];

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
    if (argc < 5 || addr(argv[3], &cfg.native_ip, &cfg.native_port)) {
        fprintf(stderr, "usage: ocabridge ENGINE NAME NATIVE_IP:PORT TOOLS [DIR]\n");
        return 2;
    }
    snprintf(engine, sizeof engine, "%s%s", strstr(argv[1], "://") ? "" : "http://", argv[1]);
    cfg.engine = engine;
    cfg.name = argv[2];
    cfg.tools = argv[4];
    cfg.dir = argc > 5 ? argv[5] : NULL;
    cfg.password = getenv("OPENCODE_PASSWORD");
    cfg.native_path = "/mcp";
    cfg.era = !era ? 2 : !strcmp(era, "auto") ? 0 : !strcmp(era, "modern") ? 1 : 2;
    cfg.call_timeout_ms = getenv("OCA_TIMEOUT_MS") ? atol(getenv("OCA_TIMEOUT_MS")) : 35000;
    cfg.max_connects = getenv("OCA_MAX_CONNECTS") ? atoi(getenv("OCA_MAX_CONNECTS")) : 0;
    cfg.event = event;
    if (!(B = calloc(1, sizeof *B)) || oca_link_global()) return 1;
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
