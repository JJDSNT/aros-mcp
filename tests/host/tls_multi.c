/* tls_multi KEYDIR - ISSUE-0013 T2: several TLS endpoints in one program, each with its own
 * loop, thread and mcp_tls instance (its own arena), beside a plain one. Ports 18894, 18895,
 * 18896 (TLS; the third with an arena too small for one handshake) and 18897 (plain).
 * SIGUSR1: endpoint 0 is stopped, its instance freed and made again, while the others serve.
 * SIGUSR2 (plat takes SIGINT and SIGTERM): all stop; each instance's arena use is printed; exit 0 when every one came back to its
 * value after init and no instance is left. */
#include "../../src/net/mcp_loop.h"
#include "../../src/net/mcp_tls.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)t; (void)a; (void)n; (void)e;
    mcp_w_cstr(w, u);
    return 0;
}

typedef struct {
    plat p; mcp_loop *l; void *mem, *tmem; mcp_tls *tls; mcp_server s; mcp_tool t; mcp_tool *tab[1];
    mcp_node sn[8]; char host[32]; const char *hosts[2]; int rc, ready, port; size_t heap, base; pthread_t th;
} ep;
static ep E[4];
static char *crt, *key;
static volatile sig_atomic_t restart, quit;

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
    b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

static void on_ready(void *v) { __atomic_store_n(&((ep *)v)->ready, 1, __ATOMIC_RELEASE); }
static void *run(void *v)
{
    ep *e = v;
    e->rc = mcp_loop_run(e->l, &e->p, on_ready, e);
    return NULL;
}

static const char *start(int i)
{
    static char *const who[4] = { "tls0", "tls1", "tls2-small", "plain" };
    ep *e = &E[i];
    mcp_profile prof = mcp_profile_default;
    mcp_loop_config cfg = { 0x7F000001u, 0, { "/mcp", NULL, NULL, 0, NULL }, 3000, 3000, 3000, 0, 0, NULL, 0, 0, 0 };
    mcp_tool t = { who[i], NULL, "x", "{\"type\":\"object\"}", e->sn, 8, 1, 1, hello, who[i], { 0, 0, 0 }, 0 };
    const char *why = NULL;
    size_t heap = i == 2 ? 1 : 0;
    memset(e, 0, sizeof *e);
    e->port = 18894 + i;
    e->t = t;
    e->t.schema_nodes = e->sn;
    e->s.name = who[i]; e->s.version = "0"; e->s.tools = e->tab; e->s.tool_cap = 1;
    sprintf(e->host, "127.0.0.1:%d", e->port);
    e->hosts[0] = e->host;
    cfg.port = (uint16_t)e->port;
    cfg.http.hosts = e->hosts;
    if (i < 3) {
        e->tmem = malloc(mcp_tls_size(prof.conns, heap));
        why = mcp_tls_init(e->tmem, mcp_tls_size(prof.conns, heap), prof.conns, heap, crt, key, &e->tls);
        if (why) return why;
        e->base = mcp_tls_in_use(e->tls);
        cfg.tls = mcp_tls_transport(e->tls);
    }
    e->mem = malloc(mcp_loop_size(&prof));
    if (mcp_server_add_tool(&e->s, &e->t)) return "tool";
    if ((why = mcp_loop_init(e->mem, mcp_loop_size(&prof), &prof, &cfg, &e->s, &e->l)) != NULL) return why;
    if (!plat_init(&e->p)) return "plat";
    pthread_create(&e->th, NULL, run, e);
    while (!__atomic_load_n(&e->ready, __ATOMIC_ACQUIRE)) plat_sleep(5);
    return NULL;
}

/* The loop has stopped: its arena must be back to its value after init. */
static int stop(int i)
{
    ep *e = &E[i];
    int ok = 1;
    plat_stop(&e->p);
    pthread_join(e->th, NULL);
    if (e->tls) {
        size_t now = mcp_tls_in_use(e->tls);
        unsigned long na, ns;
        mcp_tls_counts(e->tls, &na, &ns);
        if (e->l->n_handshakes)
            fprintf(stderr, "%s: per handshake: %lu allocations, %lu free-list steps\n", e->s.name,
                    na / e->l->n_handshakes, ns / e->l->n_handshakes);
        ok = now == e->base;
        fprintf(stderr, "%s: handshakes %lu failed %lu tls13 %lu tls12 %lu; arena base %lu peak %lu end %lu refused %lu%s\n",
                e->s.name, e->l->n_handshakes, e->l->n_handshake_failed, e->l->n_tls13, e->l->n_tls12,
                (unsigned long)e->base, (unsigned long)mcp_tls_peak(e->tls), (unsigned long)now,
                mcp_tls_refused(e->tls), ok ? "" : "  NOT BACK");
        mcp_tls_free(e->tls);
        free(e->tmem);
    } else
        fprintf(stderr, "%s: done %lu\n", e->s.name, e->l->n_done);
    plat_done(&e->p);
    free(e->mem);
    return ok && e->rc == 0;
}

static void on_usr1(int s) { (void)s; restart = 1; }
static void on_int(int s) { (void)s; quit = 1; }

int main(int argc, char **argv)
{
    char path[512];
    int i, ok = 1, restarts = 0;
    const char *why;
    if (argc < 2) return 2;
    snprintf(path, sizeof path, "%s/ec.crt", argv[1]); crt = slurp(path);
    snprintf(path, sizeof path, "%s/ec.key", argv[1]); key = slurp(path);
    if (!crt || !key) { fprintf(stderr, "no keys\n"); return 2; }
    signal(SIGUSR1, on_usr1);
    signal(SIGUSR2, on_int);
    signal(SIGPIPE, SIG_IGN);
    for (i = 0; i < 4; i++)
        if ((why = start(i)) != NULL) { fprintf(stderr, "start %d: %s\n", i, why); return 1; }
    fprintf(stderr, "ready: instances %d\n", mcp_tls_instances());
    while (!quit) {
        if (restart) {                      /* endpoint 0 goes and comes back; the others serve */
            restart = 0;
            ok &= stop(0);
            if ((why = start(0)) != NULL) { fprintf(stderr, "restart: %s\n", why); ok = 0; }
            restarts++;
            fprintf(stderr, "restarted %d: instances %d\n", restarts, mcp_tls_instances());
        }
        plat_sleep(20);
    }
    for (i = 0; i < 4; i++) ok &= stop(i);
    fprintf(stderr, "global arena peak %lu of %d\n", (unsigned long)mcp_tls_global_peak(), MCP_TLS_GLOBAL);
    fprintf(stderr, "instances left %d; %s\n", mcp_tls_instances(), ok && !mcp_tls_instances() ? "ok" : "NOT OK");
    free(crt);
    free(key);
    return ok && !mcp_tls_instances() ? 0 : 1;
}
