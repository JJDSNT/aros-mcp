#include "../../src/core/mcp_client.h"
#include "../../src/core/mcp_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)

static mcp_node N[512];
static mcp_doc D;
static int node, st;
static mcp_rx rx;

/* Every split size must agree. Returns the answer kind, or -status of feed. */
static int feed(const char *s, size_t cap, int eof)
{
    size_t n = strlen(s), step, first = 1;
    int prev = 0, k = 0;
    for (step = 1; step <= n; step += step < 8 ? 1 : 37) {
        size_t i;
        static char *buf;
        free(buf);
        buf = malloc(cap);
        mcp_rx_init(&rx, 7, buf, cap, N, 512);
        st = MCP_RX_MORE;
        for (i = 0; i < n && st == MCP_RX_MORE; i += step) st = mcp_rx_feed(&rx, s + i, n - i < step ? n - i : step);
        if (eof && st == MCP_RX_MORE) st = mcp_rx_feed(&rx, NULL, 0);
        k = st == MCP_RX_DONE ? mcp_rx_answer(&rx, &D, &node) : -10 - st;
        if (!first && k != prev) { CHECK(!"split-dependent"); }
        first = 0;
        prev = k;
    }
    return k;
}

#define OKR "{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"resultType\":\"complete\"}}"     /* 59 bytes */
#define J "Content-Type: application/json\r\n"
#define S "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
#define H "HTTP/1.1 200 OK\r\n" J
#define CLOSE(b) H "\r\n" b
#define R(b) feed(CLOSE(b), 4096, 1)

static void t_sse_resume(void)
{
    static const char bytes[] = S "\r\nretry: 90\r\nid: a:b\rdata:\r\r"
        "retry: 2x\nid: ignored\0value\n\nid: incomplete\n";
    static const char reset[] = S "\r\nid: token\n\nid\n\n";
    char buf[512];
    mcp_sse_resume resume = {0};
    size_t i;
    mcp_rx_init(&rx, 7, buf, sizeof buf, N, 512);
    rx.resume = &resume;
    for (i = 0; i < sizeof bytes - 1; i++) {
        st = mcp_rx_feed(&rx, bytes + i, 1);
        if (st != MCP_RX_MORE) break;
    }
    CHECK(i == sizeof bytes - 1);
    CHECK(mcp_rx_feed(&rx, NULL, 0) == MCP_RX_BAD && rx.stream_ended);
    CHECK(!strcmp(resume.cursor, "a:b") && resume.retry_ms == 90);
    memset(&resume, 0, sizeof resume);
    mcp_rx_init(&rx, 7, buf, sizeof buf, N, 512);
    rx.resume = &resume;
    CHECK(mcp_rx_feed(&rx, reset, sizeof reset - 1) == MCP_RX_MORE && !resume.cursor[0]);
}

static void t_rx(void)
{
    char b[512];
    sprintf(b, H "Content-Length: %d\r\n\r\n" OKR, (int)strlen(OKR));
    CHECK(feed(b, 4096, 0) == MCP_C_RESULT);
    b[strlen(b) - 1] = 0;
    CHECK(feed(b, 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(R(OKR) == MCP_C_RESULT);
    CHECK(feed("HTTP/1.1 100 Continue\r\n\r\n" CLOSE(OKR), 4096, 1) == MCP_C_RESULT);
    sprintf(b, H "Transfer-Encoding: chunked\r\n\r\n5;x=y\r\n%.5s\r\n%x\r\n%s\r\n0\r\nT: x\r\n\r\n", OKR, (unsigned)strlen(OKR) - 5, OKR + 5);
    CHECK(feed(b, 4096, 0) == MCP_C_RESULT);
    CHECK(feed(H "Transfer-Encoding: chunked\r\n\r\n\r\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(H "Transfer-Encoding: chunked\r\n\r\nffffffffffffffff\r\n", 4096, 1) == -10 - MCP_RX_LIMIT);
    CHECK(feed(H "Transfer-Encoding: chunked\r\nContent-Length: 1\r\n\r\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(H "Transfer-Encoding: gzip\r\n\r\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(H "Content-Length: 1\r\nContent-Length: 1\r\n\r\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(H "Content-Length: 99999999999999999999\r\n\r\n", 4096, 1) == -10 - MCP_RX_LIMIT);
    CHECK(feed("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n" OKR, 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed("HTTP/1.1 200 OK\r\nContent-Type: application/jsonx\r\n\r\n" OKR, 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed("ICY 200 OK\r\n\r\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(CLOSE(OKR), 100, 1) == MCP_C_RESULT);
    CHECK(feed(CLOSE(OKR), 58, 1) == -10 - MCP_RX_LIMIT);
    CHECK(feed("HTTP/1.1 200 OK\r\nX: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n\r\n", 64, 1) == -10 - MCP_RX_LIMIT);
    /* the same two refusals with a body that would otherwise be taken */
    sprintf(b, H "Content-Length: 0\r\nContent-Length: %d\r\n\r\n" OKR, (int)strlen(OKR));
    CHECK(feed(b, 4096, 1) == -10 - MCP_RX_BAD);
    sprintf(b, H "Transfer-Encoding: chunked\r\nContent-Length: %d\r\n\r\n%x\r\n%s\r\n0\r\n\r\n", (int)strlen(OKR), (unsigned)strlen(OKR), OKR);
    CHECK(feed(b, 4096, 1) == -10 - MCP_RX_BAD);
    {   /* a stream that only comments is bounded too */
        static char chunk[65536], buf[4096];
        int k;
        memset(chunk, 'x', sizeof chunk);
        for (k = 0; k < (int)sizeof chunk; k += 64) { chunk[k] = ':'; chunk[k + 63] = '\n'; }
        mcp_rx_init(&rx, 7, buf, sizeof buf, N, 512);
        st = mcp_rx_feed(&rx, S "\r\n", strlen(S) + 2);
        for (k = 0; k < 200 && st == MCP_RX_MORE; k++) st = mcp_rx_feed(&rx, chunk, sizeof chunk);
        CHECK(st == MCP_RX_LIMIT && k <= 65);
    }
    /* event streams */
    CHECK(feed(S "\r\n: hi\n\nevent: message\ndata: " OKR "\n\n", 4096, 0) == MCP_C_RESULT);
    CHECK(feed(S "\r\ndata:" OKR "\r\n\r\n", 4096, 0) == MCP_C_RESULT);
    CHECK(feed(S "\r\ndata: {\"jsonrpc\":\"2.0\",\r\rdata: " OKR "\r\r", 4096, 0) == MCP_C_RESULT);
    CHECK(feed(S "\r\ndata: {\"jsonrpc\":\"2.0\",\ndata: \"id\":7,\"result\":{}}\n\n", 4096, 0) == MCP_C_RESULT);
    CHECK(feed(S "\r\ndata: {\"jsonrpc\":\"2.0\",\"method\":\"notifications/progress\",\"params\":{}}\n\n"
               "data: {\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"x\"}\n\ndata: {\"jsonrpc\":\"2.0\",\"id\":8,\"result\":{}}\n\nid: 3\ndata: " OKR "\n\n", 4096, 0) == MCP_C_RESULT);
    CHECK(feed(S "\r\ndata: " OKR "\n", 4096, 1) == -10 - MCP_RX_BAD);
    CHECK(feed(S "\r\n: a very long comment that does not fit in the buffer at all, it is dropped as it comes, being a comment\n\ndata: " OKR "\n\n", 100, 1) == MCP_C_RESULT);
    {
        char c[512];
        sprintf(c, S "Transfer-Encoding: chunked\r\n\r\n%x\r\ndata: " OKR "\n\n\r\n", (unsigned)strlen(OKR) + 8);
        CHECK(feed(c, 4096, 0) == MCP_C_RESULT);
    }
    /* answers */
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"error\":{\"code\":-32601,\"message\":\"x\"}}") == MCP_C_ERROR);
    CHECK(feed("HTTP/1.1 404 Not Found\r\n" J "\r\n{\"jsonrpc\":\"2.0\",\"error\":{\"code\":-1,\"message\":\"x\"}}", 4096, 1) == MCP_C_ERROR);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":8,\"error\":{\"code\":-1,\"message\":\"x\"}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"error\":{\"code\":1.5,\"message\":\"x\"}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":8,\"result\":{}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":\"7\",\"result\":{}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":[]}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{},\"error\":{\"code\":1,\"message\":\"\"}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{}}") == MCP_C_RESULT);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"resultType\":\"input_required\"}}") == MCP_C_INVALID);
    CHECK(R("{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"resultType\":\"other\"}}") == MCP_C_INVALID);
    CHECK(R("[1]") == MCP_C_INVALID);
    CHECK(R("garbage") == MCP_C_INVALID);
    CHECK(feed("HTTP/1.1 500 X\r\n" J "\r\n" OKR, 4096, 1) == MCP_C_INVALID);
}

static char out[4096];
static size_t n;
static int has(const char *s)
{
    size_t k = strlen(s), i;
    for (i = 0; i + k <= n; i++) if (!memcmp(out + i, s, k)) return 1;
    return 0;
}

static void t_request(void)
{
    static const char *hosts[] = { "h:1", NULL };
    static const mcp_http_config cfg = { "/mcp", NULL, hosts, 4096, NULL };
    const mcp_peer p = { "c", "1", "h:1", "/mcp" , 0, NULL, NULL, NULL };
    static const char *schema = "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"},"
        "\"b\":{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"x-mcp-header\":\"N\"},\"t\":{\"type\":\"boolean\",\"x-mcp-header\":\"T\"}}}}}";
    mcp_node sn[64];
    mcp_doc sd;
    mcp_http_req q;
    size_t cap;
    long e;
    CHECK(mcp_json_parse(schema, strlen(schema), sn, 64, &sd) == 0);
    {   /* pages: the cursor goes back as it came, escapes and all; no cursor, no request */
        static const char *const pg[] = { "{\"tools\":[],\"nextCursor\":\"a\\\"\\u0041\\/b\"}", "{\"tools\":[],\"nextCursor\":\"\"}", "{\"tools\":[]}", "{\"nextCursor\":7}", "{\"nextCursor\":null}" };
        static const char *const want[] = { "\"cursor\":\"a\\\"\\u0041\\/b\"}}", "\"cursor\":\"\"}}" };
        mcp_node pn[16];
        mcp_doc pd;
        int k;
        for (k = 0; k < 5; k++) {
            CHECK(mcp_json_parse(pg[k], strlen(pg[k]), pn, 16, &pd) == MCP_JSON_OK);
            n = mcp_client_list(&p, 1, &pd, 0, out, sizeof out);
            CHECK((n > 0) == (k < 2));
            if (n) { out[n] = 0; CHECK(strstr(out, want[k]) != NULL); }
        }
        n = mcp_client_list(&p, 1, NULL, -1, out, sizeof out);
        out[n] = 0;
        CHECK(n && !strstr(out, "cursor"));
        CHECK(mcp_client_list(&p, 1, NULL, -1, out, 100) == 0);
    }
    n = mcp_client_request(&p, 1, "tools/list", NULL, NULL, NULL, -1, out, sizeof out);
    e = mcp_http_head_end(out, n);
    CHECK(e > 0 && mcp_http_parse(&cfg, out, (size_t)e, &q) == 0 && (size_t)e + q.content_length == n);
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\"Hello, \\u4e16\\u754c\",\"b\":{\"n\":-7.0,\"t\":false}}", &sd, 0, out, sizeof out);
    CHECK(has("Mcp-Name: t\r\n") && has("Mcp-Param-A: =?base64?SGVsbG8sIOS4lueVjA==?=\r\n") && has("Mcp-Param-N: -7\r\n") && has("Mcp-Param-T: false\r\n"));
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\" padded \"}", &sd, 0, out, sizeof out);
    CHECK(has("Mcp-Param-A: =?base64?IHBhZGRlZCA=?=\r\n") && !has("Mcp-Param-N"));
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\"line1\\nline2\"}", &sd, 0, out, sizeof out);
    CHECK(has("=?base64?bGluZTEKbGluZTI=?="));
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\"=?base64?literal?=\"}", &sd, 0, out, sizeof out);
    CHECK(has("=?base64?PT9iYXNlNjQ/bGl0ZXJhbD89?="));
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":null}", &sd, 0, out, sizeof out);
    CHECK(n && !has("Mcp-Param"));
    CHECK(mcp_client_request(&p, 1, "tools/call", "t", "{\"b\":{\"n\":9007199254740992}}", &sd, 0, out, sizeof out) == 0);
    CHECK(mcp_client_request(&p, 1, "tools/call", "t", "[]", &sd, 0, out, sizeof out) == 0);
    CHECK(mcp_client_request(&p, 1, "tools/call", "t", "{", &sd, 0, out, sizeof out) == 0);
    n = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\"x\"}", &sd, 0, out, sizeof out);
    for (cap = 0; cap < n + 5; cap++) {
        char *h = malloc(cap ? cap : 1);
        size_t k = mcp_client_request(&p, 1, "tools/call", "t", "{\"a\":\"x\"}", &sd, 0, h, cap);
        CHECK(k == (cap >= n ? n : 0) && (!k || !memcmp(h, out, n)));
        free(h);
    }
}

static void t_tools(void)
{
    static const struct { const char *s; int ok; } k[] = {
        { "{}", 1 }, { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"}}", 1 }, { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"\"}}", 0 },
        { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A B\"}}", 0 }, { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\\r\\nX\"}}", 0 },
        { "{\"a\":{\"type\":\"number\",\"x-mcp-header\":\"A\"}}", 0 }, { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":1}}", 0 },
        { "{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"},\"b\":{\"type\":\"string\",\"x-mcp-header\":\"a\"}}", 0 },
        { "{\"a\":{\"type\":\"object\",\"properties\":{\"b\":{\"type\":\"boolean\",\"x-mcp-header\":\"B\"}}}}", 1 },
        { "{\"a\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"x-mcp-header\":\"B\"}}}", 0 },
        { "{\"a\":{\"anyOf\":[{\"type\":\"string\",\"x-mcp-header\":\"B\"}]}}", 0 } };
    size_t i;
    for (i = 0; i < sizeof k / sizeof *k; i++) {
        char b[512];
        sprintf(b, "{\"name\":\"t\",\"inputSchema\":{\"type\":\"object\",\"properties\":%s}}", k[i].s);
        CHECK(mcp_json_parse(b, strlen(b), N, 512, &D) == 0);
        if (mcp_client_tool_ok(&D, 0) != k[i].ok) printf("tool %s\n", k[i].s);
        CHECK(mcp_client_tool_ok(&D, 0) == k[i].ok);
    }
}

/* ---- ISSUE-0021: the legacy era on the client ---- */
static int contains(const char *b, size_t bn, const char *x) { size_t k = strlen(x), i; for (i = 0; i + k <= bn; i++) if (!memcmp(b + i, x, k)) return 1; return 0; }

static void t_era(void)
{
    static char ob[4096];
    mcp_peer p = { "c", "1", "h:1", "/mcp", 0, NULL, NULL, NULL };
    size_t len;
    mcp_node en[64];
    mcp_doc ed;
    int e;
    /* modern, unchanged: _meta and the Mcp-* headers */
    len = mcp_client_request(&p, 2, "tools/call", "t", "{\"a\":1}", NULL, -1, ob, sizeof ob);
    CHECK(len && contains(ob, len, "MCP-Protocol-Version: 2026-07-28\r\n") && contains(ob, len, "Mcp-Method: tools/call\r\n") &&
          contains(ob, len, "Mcp-Name: t\r\n") && contains(ob, len, "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\""));
    /* legacy: no _meta, no Mcp-* headers, the agreed version and the session */
    p.legacy = 1; p.lversion = "2025-06-18"; p.session = "abc-123";
    len = mcp_client_request(&p, 2, "tools/call", "t", "{\"a\":1}", NULL, -1, ob, sizeof ob);
    CHECK(len && contains(ob, len, "MCP-Protocol-Version: 2025-06-18\r\nMCP-Session-Id: abc-123\r\n") && !contains(ob, len, "Mcp-Method") &&
          !contains(ob, len, "Mcp-Name") && !contains(ob, len, "_meta"));
    CHECK(contains(ob, len, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"t\",\"arguments\":{\"a\":1}}}"));
    p.session = NULL;
    len = mcp_client_list(&p, 1, NULL, -1, ob, sizeof ob);
    CHECK(len && contains(ob, len, "\"params\":{}}") && !contains(ob, len, "MCP-Session-Id") && contains(ob, len, "MCP-Protocol-Version: 2025-06-18"));
    len = mcp_client_initialize(&p, 1, ob, sizeof ob);
    CHECK(len && contains(ob, len, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\","
                                "\"capabilities\":{},\"clientInfo\":{\"name\":\"c\",\"version\":\"1\"}}}"));
    CHECK(!contains(ob, len, "MCP-Protocol-Version") && !contains(ob, len, "Mcp-Method"));
    p.session = "s1";
    len = mcp_client_initialized(&p, ob, sizeof ob);
    CHECK(len && contains(ob, len, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}") && contains(ob, len, "MCP-Session-Id: s1\r\n"));
    CHECK(mcp_client_initialize(&p, 1, ob, 100) == 0);
    /* the session id from the head: visible ASCII, at most 128 bytes */
    CHECK(feed(H "Mcp-Session-Id: 5f1e-9a\r\nContent-Length: 59\r\n\r\n" OKR, 4096, 0) == MCP_C_RESULT && rx.sid_n == 7 && !strcmp(rx.sid, "5f1e-9a"));
    CHECK(feed(H "Content-Length: 59\r\n\r\n" OKR, 4096, 0) == MCP_C_RESULT && rx.sid_n == 0);
    CHECK(feed(H "mcp-session-id: a b\r\nContent-Length: 59\r\n\r\n" OKR, 4096, 0) == MCP_C_RESULT && rx.sid_n == -1);
    {
        static char big[600];
        memset(big, 0, sizeof big);
        strcpy(big, H "Mcp-Session-Id: ");
        memset(big + strlen(big), 'x', 129);
        strcat(big, "\r\nContent-Length: 59\r\n\r\n" OKR);
        CHECK(feed(big, 4096, 0) == MCP_C_RESULT && rx.sid_n == -1);
    }
    /* 202: taken, no message */
    CHECK(feed("HTTP/1.1 202 Accepted\r\nContent-Length: 0\r\n\r\n", 4096, 0) == MCP_C_INVALID && st == MCP_RX_DONE && rx.status == 202);
    /* the probe's rules */
#define PR(status, json) (mcp_json_parse(json, strlen(json), en, 64, &ed) == 0 ? \
        mcp_client_probe(status, mcp_json_get(&ed, 0, "error") >= 0 ? MCP_C_ERROR : MCP_C_RESULT, &ed, \
                         mcp_json_get(&ed, 0, "error") >= 0 ? mcp_json_get(&ed, 0, "error") : mcp_json_get(&ed, 0, "result")) : -9)
    CHECK(PR(200, "{\"result\":{\"supportedVersions\":[\"2026-07-28\"]}}") == MCP_ERA_MODERN);
    CHECK(PR(200, "{\"result\":{\"supportedVersions\":[\"2025-11-25\",\"2026-07-28\"]}}") == MCP_ERA_MODERN);
    /* ISSUE-0004: a lenient legacy server answers any method with a result; not a DiscoverResult */
    CHECK(PR(200, "{\"result\":{}}") == MCP_ERA_LEGACY);
    CHECK(PR(200, "{\"result\":{\"supportedVersions\":[\"2025-11-25\"]}}") == MCP_ERA_LEGACY);
    CHECK(PR(200, "{\"result\":{\"supportedVersions\":\"2026-07-28\"}}") == MCP_ERA_LEGACY);
    CHECK(PR(400, "{\"error\":{\"code\":-32022,\"message\":\"x\",\"data\":{\"supported\":[\"2025-11-25\"]}}}") == MCP_ERA_LEGACY);
    CHECK(PR(400, "{\"error\":{\"code\":-32022,\"message\":\"x\",\"data\":{\"supported\":[\"2026-07-28\"]}}}") == -1);
    CHECK(PR(400, "{\"error\":{\"code\":-32022,\"message\":\"x\",\"data\":{\"supported\":[\"2027-01-01\"]}}}") == -1);
    CHECK(PR(400, "{\"error\":{\"code\":-32022,\"message\":\"x\"}}") == -1);
    CHECK(PR(400, "{\"error\":{\"code\":-32020,\"message\":\"x\"}}") == -1);
    CHECK(PR(400, "{\"error\":{\"code\":-32021,\"message\":\"x\"}}") == -1);
    CHECK(PR(400, "{\"error\":{\"code\":-32000,\"message\":\"Bad Request: no session\"}}") == MCP_ERA_LEGACY);
    CHECK(PR(200, "{\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}") == MCP_ERA_LEGACY);
    CHECK(mcp_client_probe(400, MCP_C_INVALID, &ed, 0) == MCP_ERA_LEGACY);
    CHECK(mcp_client_probe(405, MCP_C_INVALID, &ed, 0) == MCP_ERA_LEGACY);
    CHECK(mcp_client_probe(500, MCP_C_INVALID, &ed, 0) == -1);
    CHECK(mcp_client_probe(200, MCP_C_INVALID, &ed, 0) == -1);
    e = mcp_json_parse("{\"code\":-32601,\"message\":\"m\"}", 29, en, 64, &ed);
    CHECK(e == 0 && mcp_client_code(&ed, 0) == -32601);
}

int main(void)
{
    t_rx(); t_sse_resume(); t_request(); t_tools(); t_era();
    /* noise: no crash, no hang */
    {
        unsigned s = 1;
        long i;
        static const char *seed = S "Transfer-Encoding: chunked\r\n\r\n10\r\ndata: {\"id\":7,\r\n4\r\n\"a\":\r\n0\r\n\r\n";
        for (i = 0; i < 100000; i++) {
            char b[256], rb[128];
            size_t len = strlen(seed), j;
            memcpy(b, seed, len);
            for (j = 0; j < 4; j++) { s = s * 1103515245u + 12345u; b[(s >> 16) % len] = (char)(s >> 8); }
            mcp_rx_init(&rx, 7, rb, sizeof rb, N, 512);
            mcp_rx_feed(&rx, b, len);
            if (mcp_rx_feed(&rx, NULL, 0) == MCP_RX_MORE) CHECK(0);
            mcp_rx_answer(&rx, &D, &node);
        }
    }
    printf("client: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
