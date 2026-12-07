/* ocamulti (host): the OpenCode bridge for several remote servers (oca_multi over mcp_hub), on
 * POSIX, for the benches under ASan/UBSan and TSAN, with the host caller. Events are JSON lines.
 *
 *   ocamulti ENGINE [DIR]                    ENGINE: http://host:port
 *   env: OPENCODE_PASSWORD; OCA_MAX (servers, default 4), OCA_WORKERS (default 2); OCA_SECONDS (then
 *        quit; 0 until SIGINT or "quit"); OCA_CMD: a file polled every 100 ms, its lines consumed:
 *          add NAME IP:PORT TOOLS [token=FILE] [lab] [ca=FILE] [tlsname=NAME] [callers=N]
 *              [era=auto|modern|legacy] [timeout=MS]
 *          remove NAME
 *          quit
 *        TOOLS: comma-separated names, or * (all, at most 8). No credential is printed. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "oca_multi.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t out_mu = PTHREAD_MUTEX_INITIALIZER;
static oca_multi M;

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

static void event(void *ctx, const oca_mevent *me)
{
    static const char *const kinds[] = { "state", "catalog", "call", "end", "note", "refused" };
    const oca_event *e = &me->e;
    const char *k = e->kind == OCA_MEV_ATT ? "att" : e->kind == OCA_MEV_SERVER ? "server" : e->kind == OCA_MEV_REMOVED ? "removed"
                    : e->kind >= 0 && e->kind <= OCA_EV_REFUSED ? kinds[e->kind] : "?";
    (void)ctx;
    pthread_mutex_lock(&out_mu);
    printf("{\"ev\":\"%s\",\"att\":", k);
    jstr(me->att);
    printf(",\"index\":%d,\"gen\":%u,\"slot\":%d", me->index, e->gen, e->slot);
    if (e->kind == OCA_MEV_ATT) { printf(",\"state\":"); jstr(oca_att_state_name(me->state)); }
    if (e->kind == OCA_MEV_SERVER) { printf(",\"state\":"); jstr(mcp_hub_state_name(me->state)); }
    if (e->kind == OCA_EV_END)
        printf(",\"outcome\":\"%s\",\"effect\":\"%s\",\"delivered\":%d,\"ms\":%lu", oca_outcome_name(e->outcome),
               e->effect == OCA_F_NONE ? "none" : e->effect == OCA_F_UNKNOWN ? "unknown" : "done", e->delivered, (unsigned long)e->ms);
    if (e->kind == OCA_EV_REFUSED) printf(",\"reason\":\"%s\"", e->reason ? e->reason : "");
    if (e->tool) { printf(",\"tool\":"); jstr(e->tool); }
    if (e->text) { printf(",\"text\":"); jstr(e->text); }
    printf("}\n");
    fflush(stdout);
    pthread_mutex_unlock(&out_mu);
}

static void say(const char *what, const char *text)
{
    pthread_mutex_lock(&out_mu);
    printf("{\"ev\":\"%s\",\"text\":", what);
    jstr(text);
    printf("}\n");
    fflush(stdout);
    pthread_mutex_unlock(&out_mu);
}

static char *slurp(const char *path, size_t max)
{
    FILE *f = fopen(path, "rb");
    char *b;
    size_t n;
    if (!f) return NULL;
    if (!(b = calloc(1, max + 1))) { fclose(f); return NULL; }
    n = fread(b, 1, max, f);
    fclose(f);
    b[n] = 0;
    return b;
}

/* add NAME IP:PORT TOOLS [options] */
static void add(char *line)
{
    oca_att_cfg a;
    char *tok, *save = NULL, *name, *addr, *tools, *token = NULL, *ca = NULL;
    unsigned b1, b2, b3, b4, port;
    memset(&a, 0, sizeof a);
    name = strtok_r(line, " \t", &save);
    addr = strtok_r(NULL, " \t", &save);
    tools = strtok_r(NULL, " \t", &save);
    if (!name || !addr || !tools || sscanf(addr, "%u.%u.%u.%u:%u", &b1, &b2, &b3, &b4, &port) != 5) { say("error", "add NAME IP:PORT TOOLS"); return; }
    a.name = name;
    a.tools = tools;
    a.server.ip = b1 << 24 | b2 << 16 | b3 << 8 | b4;
    a.server.port = (uint16_t)port;
    while ((tok = strtok_r(NULL, " \t", &save)) != NULL) {
        if (!strncmp(tok, "token=", 6)) {
            char *t = slurp(tok + 6, MCP_HUB_TOKEN);
            if (!t) { say("error", "token file unreadable"); free(ca); return; }
            t[strcspn(t, "\r\n")] = 0;
            free(token);
            token = t;
        } else if (!strcmp(tok, "lab")) a.server.lab = 1;
        else if (!strncmp(tok, "ca=", 3)) {
            free(ca);
            if (!(ca = slurp(tok + 3, MCP_HUB_CA_MAX - 1))) { say("error", "CA file unreadable"); free(token); return; }
        } else if (!strncmp(tok, "tlsname=", 8)) a.server.tls_name = tok + 8;
        else if (!strncmp(tok, "callers=", 8)) a.server.callers = atoi(tok + 8);
        else if (!strncmp(tok, "timeout=", 8)) a.server.timeout_ms = atol(tok + 8);
        else if (!strcmp(tok, "era=modern")) a.server.era = MCP_HUB_ERA_MODERN;
        else if (!strcmp(tok, "era=legacy")) a.server.era = MCP_HUB_ERA_LEGACY;
    }
    a.server.token = token;
    a.server.tls_ca = ca;
    if (oca_multi_add(&M, &a)) say("error", "add not taken");
    if (token) { volatile char *p = token; size_t k, n = strlen(token); for (k = 0; k < n; k++) p[k] = 0; free(token); }
    free(ca);
}

static void *net(void *arg)
{
    const oca_multi_cfg *cfg = arg;
    if (oca_multi_run(&M, cfg)) say("error", "the bridge did not start");
    say("stopped", "net task ended");
    return NULL;
}

static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

int main(int argc, char **argv)
{
    oca_multi_cfg cfg;
    pthread_t t;
    const char *cmd = getenv("OCA_CMD");
    long seconds = getenv("OCA_SECONDS") ? atol(getenv("OCA_SECONDS")) : 0, ticks = 0;
    if (argc < 2) { fprintf(stderr, "ocamulti ENGINE [DIR]\n"); return 2; }
    signal(SIGPIPE, SIG_IGN);
    memset(&cfg, 0, sizeof cfg);
    cfg.engine = argv[1];
    cfg.dir = argc > 2 ? argv[2] : NULL;
    cfg.password = getenv("OPENCODE_PASSWORD");
    cfg.max_servers = getenv("OCA_MAX") ? atoi(getenv("OCA_MAX")) : 0;
    cfg.workers = getenv("OCA_WORKERS") ? atoi(getenv("OCA_WORKERS")) : 0;
    cfg.event = event;
    {
        const char *why;
        if (oca_link_global(&why)) { say("error", why); return 1; }
    }
    if (pthread_create(&t, NULL, net, &cfg)) return 1;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    while (!oca_multi_up(&M) && ticks++ < 100) usleep(10000);
    say("up", oca_multi_up(&M) ? "yes" : "no");
    printf("{\"ev\":\"sizes\",\"attachment\":%lu,\"hub\":%lu}\n", (unsigned long)oca_att_size(), (unsigned long)mcp_hub_size());
    fflush(stdout);
    ticks = 0;
    while (!stop && oca_multi_up(&M)) {
        if (cmd) {
            char *text = slurp(cmd, 65536), *line, *save = NULL;
            if (text && *text) {
                FILE *f = fopen(cmd, "w");
                if (f) fclose(f);
                for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
                    if (!strncmp(line, "add ", 4)) add(line + 4);
                    else if (!strncmp(line, "remove ", 7)) { if (oca_multi_remove(&M, line + 7)) say("error", "remove not taken"); }
                    else if (!strcmp(line, "quit")) stop = 1;
                }
            }
            free(text);
        }
        usleep(100000);
        if (seconds && ++ticks >= seconds * 10) stop = 1;
    }
    oca_multi_quit(&M);
    pthread_join(t, NULL);
    printf("{\"ev\":\"bytes\",\"attachments\":%lu}\n", (unsigned long)M.bytes);
    fflush(stdout);
    return 0;
}
