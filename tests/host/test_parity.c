/* The same request to a plain tool and to one behind a session must mean the same:
 * authorization, argument checks, result, errors, limits and the one conclusion. */
#include "../../src/core/mcp_host.h"
#include <stdio.h>
#include <string.h>
static long checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %d %s: %.*s / %.*s\n", __LINE__, #x, (int)on[0], out[0], (int)on[1], out[1]); } } while (0)
static void nop(void *c) { (void)c; }
static char out[2][4096];
static size_t on[2];
static int calls;

enum { ECHO, TEXT, FAIL, BADJSON, TWO, HUGE, NOTEXT, MANY, N };
static int answer(int k, const char *args, size_t n, char *b, size_t cap, size_t *len, int *err)
{
    size_t i;
    *err = 0;
    switch (k) {
    case ECHO: memcpy(b, args, n); *len = n; return 1;
    case TEXT: memcpy(b, "\"h\\u00e9llo\"", 12); *len = 12; return 1;
    case FAIL: memcpy(b, "no such disk", 12); *len = 12; *err = 1; return 1;
    case BADJSON: memcpy(b, "{\"a\":", 5); *len = 5; return 1;
    case TWO: memcpy(b, "1 2", 3); *len = 3; return 1;
    case HUGE: b[0] = '"'; for (i = 1; i < cap - 1; i++) b[i] = 'x'; b[cap - 1] = '"'; *len = cap; return 1;
    case MANY: b[0] = '['; for (i = 0; i < 400; i++) { b[1 + 2 * i] = '1'; b[2 + 2 * i] = ','; } b[800] = ']'; *len = 801; return 1;
    case NOTEXT: memcpy(b, "\xff\xfe", 2); *len = 2; *err = 1; return 1;
    }
    return 0;
}
static int plain(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    static char b[4000];
    size_t len;
    int err;
    mcp_span raw = mcp_json_raw(a, n), s;
    (void)t;
    calls++;
    answer(*(int *)u, raw.p, raw.n, b, sizeof b - 1, &len, &err);
    if (err) { b[len] = 0; *e = b; return 1; }
    s.p = b;
    s.n = len;
    mcp_w_raw(w, s);
    return 0;
}
static const char *const names[N] = { "echo", "text", "fail", "badjson", "two", "huge", "notext", "many" };
#define SCHEMA "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"maximum\":9}},\"required\":[\"n\"]}"
static mcp_tool tools[N + 1], ptools[N + 1];
static mcp_node sn[2][N + 1][32];
static int kinds[N + 1];
static mcp_tool *table[N + 1];
static mcp_node nodes[2][256];
static mcp_server sv[2];
static mcp_pool pool;
static mcp_req reqs[2];
static mcp_session sess;
static mcp_session *sessions[1] = { &sess };
static mcp_pcall pc[1];
static char buf[4000];
static mcp_account ac[2] = { { 9000, 0, 9000, 0, 0, 0, 0 }, { 9000, 0, 9000, 0, 0, 0, 0 } };
static mcp_ledger led = { 9000, 9000, 0, 0, ac, 2 };
static mcp_host host;
static mcp_span idspan;
static void got(void *c, mcp_span id) { (void)c; idspan = id; }

static int assign(void *c, const mcp_session *s, const void *e) { (void)c; (void)s; return *(const char *)e - '0'; }

static void both(const char *body, int *st)
{
    mcp_req *r = mcp_pool_create(&pool), *t;
    mcp_token tok;
    memset(&tok, 0, sizeof tok);
    tok.id = got;
    st[0] = mcp_server_handle(&sv[0], NULL, &tok, body, strlen(body), out[0], sizeof out[0], &on[0]);
    mcp_req_submit(r);
    t = mcp_pool_take(&pool);
    tok.req = t;
    st[1] = mcp_server_handle(&sv[1], NULL, &tok, body, strlen(body), out[1], sizeof out[1], &on[1]);
    if (st[1] == MCP_DEFERRED) {
        mcp_pcall *c = mcp_prov_take(&sess, sess.gen);
        size_t len;
        int err;
        calls++;
        answer((int)(c->tool - ptools), c->buf, c->len, c->buf, c->cap, &len, &err);
        CHECK(mcp_prov_answer(c, c->serial, len, err) == 1);
        t = mcp_pool_take(&pool);
        CHECK(t == r);
        st[1] = mcp_host_complete(&sv[1], t, idspan, out[1], sizeof out[1], &on[1]);
    }
    CHECK(mcp_req_finish(t) == 1);          /* exactly one conclusion, DONE, both ways */
    CHECK(mcp_req_outcome(r) == MCP_O_DONE && mcp_req_cancel(r, MCP_O_TIMEOUT) == 0);
    mcp_req_release(t);
    mcp_req_release(r);
}

#define BODY "{\"jsonrpc\":\"2.0\",\"id\":\"k\\\"1\",\"method\":\"%s\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}%s}}"
int main(void)
{
    static const mcp_pool_ops ops = { nop, nop, nop, nop, NULL };
    static const char *const args[] = { "{\"n\":1}", "{\"n\":1,\"x\":[null,{\"y\":\"\\u00e9\"}]}", "{}", "{\"n\":10}", "{\"n\":\"1\"}", "[]", "1", "{\"n\":1e0}" };
    char body[1024], p[512];
    int k, st[2];
    size_t a;
    mcp_pool_init(&pool, &ops, reqs, 2);
    for (k = 0; k <= N; k++) {
        mcp_tool t = { k < N ? names[k] : "hidden", NULL, "d", SCHEMA, sn[0][k], 32, 1, k < N, plain, &kinds[k], { 0, 0, 0 } };
        kinds[k] = k;
        tools[k] = t;
        ptools[k] = t;
        ptools[k].schema_nodes = sn[1][k];
        ptools[k].fn = NULL;
    }
    for (k = 0; k < 2; k++) { sv[k].name = "p"; sv[k].version = "0"; sv[k].nodes = nodes[k]; sv[k].node_cap = 256; }
    sv[0].tools = table;
    sv[0].tool_cap = N + 1;
    for (k = 0; k <= N; k++) CHECK(mcp_server_add_tool(&sv[0], &tools[k]) == NULL);
    pc[0].buf = buf; pc[0].cap = sizeof buf;
    sess.calls = pc; sess.ncalls = 1; sess.max_quarantine = 1; sess.max_failures = 1; sess.tools = ptools; sess.ntools = N + 1;
    sess.wake = nop; sess.ledger = &led; sess.block = 4000;
    mcp_host_init(&host, &sv[1], sessions, 1, &pool);
    CHECK(mcp_host_open(&host, &sess, NULL) == NULL);

    for (k = 0; k <= N; k++)
        for (a = 0; a < sizeof args / sizeof *args; a++) {
            int c0;
            sprintf(p, ",\"name\":\"%s\",\"arguments\":%s", k < N ? names[k] : "hidden", args[a]);
            sprintf(body, BODY, "tools/call", p);
            calls = 0;
            both(body, st);
            c0 = calls;
            CHECK(st[0] == st[1]);
            CHECK(on[0] == on[1] && !memcmp(out[0], out[1], on[0]));
            CHECK(c0 == 0 || c0 == 2);              /* reached both or neither */
            if (k == MANY && c0) CHECK(st[0] == 200 && strstr(out[0], "exceeds"));
            if (k == N) CHECK(c0 == 0);             /* not authorized: never reached */
        }
    sprintf(body, BODY, "tools/list", "");
    both(body, st);
    CHECK(st[0] == 200 && st[1] == 200 && on[0] == on[1] && !memcmp(out[0], out[1], on[0]));
    /* blanks around an answer, an answer longer than its slot claims, arguments beyond it */
    {
        mcp_span id, v;
        mcp_session other = sess;
        mcp_tool t2 = ptools[0];
        id.p = "1"; id.n = 1;
        v.p = " \n{\"a\":1} \t"; v.n = 11;
        CHECK(mcp_server_complete(&sv[1], id, v, 0, out[0], sizeof out[0], &on[0]) == 200);
        v.p = "{\"a\":1}"; v.n = 7;
        CHECK(mcp_server_complete(&sv[1], id, v, 0, out[1], sizeof out[1], &on[1]) == 200);
        CHECK(on[0] == on[1] && !memcmp(out[0], out[1], on[0]));
        v.n = 0;
        CHECK(mcp_server_complete(&sv[1], id, v, 0, out[0], sizeof out[0], &on[0]) == 500);
        /* names are taken, whoever asks; a session tool has no callback */
        {
            static mcp_session s2;
            static mcp_pcall pc2[1];
            static char b2[16];
            mcp_session *both_s[2] = { &sess, &s2 };
            mcp_host h2 = host;
            s2 = other;
            s2.state = MCP_P_UNUSED; s2.charged = 0; s2.calls = pc2; s2.tools = &t2; s2.ntools = 1;
            pc2[0].buf = b2; pc2[0].cap = sizeof b2;
            h2.sessions = both_s; h2.count = 2;
            CHECK(mcp_host_open(&h2, &s2, NULL) != NULL);
            t2.name = "fresh";
            t2.fn = plain;
            CHECK(mcp_host_open(&h2, &s2, NULL) != NULL);
            t2.fn = NULL;
            s2.account = 1;                 /* what the session says of itself is not asked */
            CHECK(mcp_host_open(&h2, &s2, NULL) == NULL && s2.account == 0);
            CHECK(mcp_prov_close(&s2, s2.gen) == 1);
            h2.assign = assign;
            CHECK(mcp_host_open(&h2, &s2, "1") == NULL && s2.account == 1 && ac[1].used == 4000 && mcp_prov_close(&s2, s2.gen) == 1 && ac[1].used == 0);
            CHECK(mcp_host_open(&h2, &s2, "0") == NULL && s2.account == 0 && mcp_prov_close(&s2, s2.gen) == 1);
            CHECK(mcp_host_open(&h2, &s2, "9") == NULL && s2.account == 0 && mcp_prov_close(&s2, s2.gen) == 1);
            h2.assign = NULL;
            CHECK(mcp_host_open(&h2, &s2, NULL) == NULL);
            /* larger than the slot: refused before the provider, as a tool error */
            {
                mcp_req *r = mcp_pool_create(&pool), *t;
                mcp_token tok;
                int c;
                memset(&tok, 0, sizeof tok);
                sv[1].dir = &h2.dir;
                h2.dir.ctx = &h2;
                mcp_req_submit(r);
                t = mcp_pool_take(&pool);
                tok.req = t;
                sprintf(body, BODY, "tools/call", ",\"name\":\"fresh\",\"arguments\":{\"n\":1,\"x\":\"0123456789\"}");
                c = mcp_server_handle(&sv[1], NULL, &tok, body, strlen(body), out[0], sizeof out[0], &on[0]);
                CHECK(c == 200 && strstr(out[0], "not accepting"));
                /* an answer that claims more than the slot holds */
                sprintf(body, BODY, "tools/call", ",\"name\":\"fresh\",\"arguments\":{\"n\":1}");
                c = mcp_server_handle(&sv[1], NULL, &tok, body, strlen(body), out[0], sizeof out[0], &on[0]);
                CHECK(c == MCP_DEFERRED);
                { mcp_pcall *pcx = mcp_prov_take(&s2, s2.gen); mcp_prov_answer(pcx, pcx->serial, 1000, 0); }
                t = mcp_pool_take(&pool);
                CHECK(mcp_host_complete(&sv[1], t, id, out[0], sizeof out[0], &on[0]) == 500);
                CHECK(t->call == NULL);
                mcp_req_finish(t); mcp_req_release(t); mcp_req_release(r);
                CHECK(mcp_prov_close(&s2, s2.gen) == 1 && mcp_prov_idle(&s2));      /* no reference forgotten */
            }
        }
        CHECK(mcp_host_done(&host) == 0 && sv[1].dir != NULL);
        CHECK(mcp_prov_close(&sess, sess.gen) == 1 && mcp_prov_idle(&sess) && mcp_pool_idle(&pool));
    }
    CHECK(mcp_host_done(&host) == 1 && sv[1].dir == NULL);
    printf("parity: %ld checks, %ld failures\n", checks, fails);
    return fails != 0;
}
