/* The real server loop on the test host. posix_server PORT [RUN_MS] */
#define _GNU_SOURCE
#include "fixture.h"
#include "../../src/net/mcp_loop.h"
#include "../../src/core/mcp_host.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static int fx_sleep(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int64_t ms = 0;
    (void)u;
    mcp_json_int(a, mcp_json_get(a, n, "ms"), &ms);
    fprintf(stderr, "sleep start %lld\n", (long long)ms);     /* benches count what reached the server */
    for (; ms > 0; ms -= 10) {
        if (tok->cancelled(tok->ctx)) {
            fprintf(stderr, "sleep cancelled\n");
            *err = "cancelled";
            return 1;
        }
        plat_sleep(10);
    }
    mcp_w_cstr(w, "slept");
    return 0;
}

static mcp_loop *loop;
static plat net;

/* ---- a provider in another thread (model C) ---- */
static pthread_mutex_t pm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pc = PTHREAD_COND_INITIALIZER;
static int pwake, pstop, prelease, want_gone, want_open, want_signal;
static mcp_session sess;
static mcp_session *sessions[1] = { &sess };
static mcp_pcall pcalls[2];
static char pbuf[2][512];
static mcp_node pn[2][16];
static mcp_tool ptools[2] = {
    { "p_echo", NULL, "Provider echo", "{\"type\":\"object\"}", pn[0], 16, 1, 1, NULL, NULL, { 0, 0, 0 }, 0 },
    { "p_hang", NULL, "Provider that does not answer", "{\"type\":\"object\"}", pn[1], 16, 1, 1, NULL, NULL, { 0, 0, 0 }, 0 },
};
static mcp_host host;
static uint64_t pgen;
static mcp_account accounts[1] = { { 2048, 0, 1024, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 2048, 1024, 0, 0, accounts, 1 };

static void pw(void *v)
{
    (void)v;
    pthread_mutex_lock(&pm);
    pwake = 1;
    pthread_cond_signal(&pc);
    pthread_mutex_unlock(&pm);
}

static void *provider(void *v)
{
    mcp_pcall *held[2] = { NULL, NULL }, *c;
    int i, stop = 0;
    (void)v;
    while (!stop) {
        int rel;
        pthread_mutex_lock(&pm);
        while (!pwake && !pstop && !prelease) pthread_cond_wait(&pc, &pm);
        pwake = 0;
        rel = prelease;
        prelease = 0;
        stop = pstop;
        pthread_mutex_unlock(&pm);
        while ((c = mcp_prov_take(&sess, __atomic_load_n(&pgen, __ATOMIC_ACQUIRE))) != NULL) {
            if (!strcmp(c->tool->name, "p_hang")) { for (i = 0; i < 2 && held[i]; i++) ; held[i] = c; continue; }
            mcp_prov_answer(c, c->serial, c->len, 0);      /* the arguments are the answer */
        }
        for (i = 0; i < 2 && (rel || stop); i++)
            if (held[i]) { memcpy(held[i]->buf, "\"late\"", 6); mcp_prov_answer(held[i], held[i]->serial, 6, 0); held[i] = NULL; }
    }
    return NULL;
}

/* Control tools set a flag; the owner acts on it in its tick. */
static int fx_ctl(void *u, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    (void)tok; (void)a; (void)n; (void)err;
    pthread_mutex_lock(&pm);
    *(int *)u = 1;
    pthread_cond_signal(&pc);
    pthread_mutex_unlock(&pm);
    mcp_w_cstr(w, "ok");
    return 0;
}

static const char *last_open = "never";
static int changes;
static long tick(void *v)
{
    int g, o, sg;
    (void)v;
    pthread_mutex_lock(&pm);
    g = want_gone; o = want_open; sg = want_signal;
    want_gone = want_open = want_signal = 0;
    pthread_mutex_unlock(&pm);
    if (g) mcp_prov_gone(&sess, 0);
    if (o) { last_open = mcp_host_open(&host, &sess, NULL); __atomic_store_n(&pgen, sess.gen, __ATOMIC_RELEASE); fprintf(stderr, "open: %s\n", last_open ? last_open : "ok"); }
    if (sg) { mcp_prov_signal(&sess, sess.gen); mcp_prov_signal(&sess, sess.gen); }
    changes += mcp_host_changed(&host);
    return 20;
}
static void ready(void *v) { (void)v; want_open = 1; plat_set_tick(&net, 0, tick, NULL); }

static mcp_node cn[4][8];
static mcp_tool ctl[4] = {
    { "c_release", NULL, "x", "{\"type\":\"object\"}", cn[0], 8, 0, 1, fx_ctl, &prelease, { 0, 0, 0 }, 0 },
    { "c_gone", NULL, "x", "{\"type\":\"object\"}", cn[1], 8, 0, 1, fx_ctl, &want_gone, { 0, 0, 0 }, 0 },
    { "c_open", NULL, "x", "{\"type\":\"object\"}", cn[2], 8, 0, 1, fx_ctl, &want_open, { 0, 0, 0 }, 0 },
    { "c_signal", NULL, "x", "{\"type\":\"object\"}", cn[3], 8, 0, 1, fx_ctl, &want_signal, { 0, 0, 0 }, 0 },
};

static mcp_node sn[32];
static mcp_tool t_sleep = { "sleep", NULL, "Waits",
    "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":60000}},\"required\":[\"ms\"]}",
    sn, 32, 1, 1, fx_sleep, NULL, { 0, 0, 0 }, 0 };
static mcp_tool *table[24];


#ifdef MCP_TLS
#include "../../src/net/mcp_tls.h"
static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}
#endif

int main(int argc, char **argv)
{
    char h1[32], h2[32];
    const char *hosts[] = { h1, h2, NULL };
    int port = argc > 1 ? atoi(argv[1]) : 8765, rc;
    mcp_profile prof = mcp_profile_default;
    void *mem;
    mcp_loop_config cfg = { 0x7F000001u, (uint16_t)port, { "/mcp", NULL, hosts, 0, NULL }, 3000,
                            argc > 2 ? atoi(argv[2]) : 30000, 3000, 2000, 2000, NULL, 0, 0, 0 };
    const char *err;
    pthread_t pt;
    int i;
    sprintf(h1, "127.0.0.1:%d", port);
    sprintf(h2, "localhost:%d", port);
    fx.tools = table;
    fx.tool_cap = 24;
    err = fx_init(8);
    if (!err) err = mcp_server_add_tool(&fx, &t_sleep);
    for (i = 0; i < 4 && !err; i++) err = mcp_server_add_tool(&fx, &ctl[i]);
    for (i = 0; i < 2; i++) { pcalls[i].buf = pbuf[i]; pcalls[i].cap = sizeof pbuf[i]; }
    sess.name = "thread"; sess.ledger = &ledger; sess.block = 1536; sess.calls = pcalls; sess.ncalls = 2; sess.max_quarantine = 1; sess.max_failures = 5;
    sess.tools = ptools; sess.ntools = 2; sess.wake = pw;
    if (getenv("SMALL")) prof = mcp_profile_small;
    else prof.workers = 3;
    if (getenv("NOLEGACY")) fx.no_legacy = 1;     /* modern only (ISSUE-0021) */
    /* ADR 015: TOKEN_FILE, the Bearer token (first line); PLAIN_AUTH=1 allows it without TLS */
    static char token[300];
    if (getenv("TOKEN_FILE")) {
        FILE *tf = fopen(getenv("TOKEN_FILE"), "r");
        if (!tf || !fgets(token, sizeof token, tf)) err = "TOKEN_FILE unreadable";
        if (tf) fclose(tf);
        token[strcspn(token, "\r\n")] = 0;
        cfg.http.bearer = token;
    }
    cfg.auth_plain = getenv("PLAIN_AUTH") != NULL;
#ifdef MCP_TLS
    /* TLS_CERT, TLS_KEY: PEM files; TLS_HEAP: pool bytes per connection (to test its bound). */
    mcp_tls *tls = NULL;
    void *tmem = NULL;
    if (!err && getenv("TLS_CERT")) {
        char *crt = slurp(getenv("TLS_CERT")), *key = slurp(getenv("TLS_KEY") ? getenv("TLS_KEY") : "");
        size_t heap = getenv("TLS_HEAP") ? (size_t)atol(getenv("TLS_HEAP")) : 0;
        tmem = malloc(mcp_tls_size(prof.conns, heap));
        err = crt && key ? mcp_tls_init(tmem, mcp_tls_size(prof.conns, heap), prof.conns, heap, crt, key, &tls) : "TLS_CERT or TLS_KEY unreadable";
        if (!err) cfg.tls = mcp_tls_transport(tls);
        if (!err) fprintf(stderr, "tls base=%lu reserved=%lu\n", (unsigned long)mcp_tls_in_use(tls),
                          (unsigned long)mcp_tls_size(prof.conns, heap));
        free(crt);
        free(key);
    }
#endif
    mem = malloc(mcp_loop_size(&prof));
    if (!err) err = mcp_loop_init(mem, mcp_loop_size(&prof), &prof, &cfg, &fx, &loop);
    if (err) { fprintf(stderr, "%s\n", err); return 1; }
    mcp_host_init(&host, &fx, sessions, 1, &loop->pool);
    host.page = prof.out - MCP_LIST_HEAD;
    pthread_create(&pt, NULL, provider, NULL);
    if (!plat_init(&net)) { fprintf(stderr, "%s\n", err ? err : "plat"); return 1; }
    rc = mcp_loop_run(loop, &net, ready, NULL);
    pthread_mutex_lock(&pm);
    pstop = 1;
    pthread_cond_signal(&pc);
    pthread_mutex_unlock(&pm);
    pthread_join(pt, NULL);
    i = mcp_prov_close(&sess, sess.gen);
    fprintf(stderr, "session closed %d idle %d changes %d\n", i, mcp_prov_idle(&sess), changes);
    fprintf(stderr, "loop rc=%d done=%lu cancelled=%lu timeout=%lu refused=%lu gone=%lu modern=%lu legacy=%lu version=%lu auth_refused=%lu\n", rc,
            loop->n_done, loop->n_cancelled, loop->n_timeout, loop->n_refused, loop->n_gone, loop->n_modern, loop->n_legacy,
            loop->n_version, loop->n_auth_refused);
#ifdef MCP_TLS
    if (tls) {
        fprintf(stderr, "tls handshakes=%lu failed=%lu refused=%lu tls13=%lu tls12=%lu last=%s/%s peak=%lu in_use=%lu\n",
                loop->n_handshakes, loop->n_handshake_failed, loop->n_handshake_refused, loop->n_tls13, loop->n_tls12,
                loop->tls_version ? loop->tls_version : "-", loop->tls_suite ? loop->tls_suite : "-",
                (unsigned long)mcp_tls_peak(tls), (unsigned long)mcp_tls_in_use(tls));
        mcp_tls_free(tls);
    }
    free(tmem);
#endif
    plat_done(&net);
    free(mem);
    return rc;
}
