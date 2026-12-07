#include "fixture.h"
#include <stdio.h>
#include <stdlib.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static mcp_node N[512];
static mcp_doc D;

/* Exact-size heap copy, so ASan sees any read past the end. */
static int parse(const char *s, size_t n)
{
    static char *keep;
    free(keep);
    keep = malloc(n ? n : 1);
    memcpy(keep, s, n);
    return mcp_json_parse(keep, n, N, 512, &D);
}
#define P(s) parse(s, sizeof(s) - 1)

static void t_json(void)
{
    static const char *bad[] = { "", " ", "{", "[", "[1,]", "{\"a\":1,}", "{,}", "[,1]", "01", "-", "1.", ".5",
        "1e", "+1", "NaN", "tru", "nul", "'a'", "\"a", "\"\\x\"", "\"\\u12\"", "\"\\ud800\"", "\"\\ud800\\u0041\"",
        "\"\\udc00\"", "\"\t\"", "1 2", "{\"a\" 1}", "{1:2}", "[1}", "{\"a\":1]", "]", "\xef\xbb\xbf{}",
        "\"\x80\"", "\"\xc0\x80\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\"", "\"\xe2\x82\"", "{\"a\":1,\"a\":2}",
        "{\"a\":1,\"\\u0061\":2}", "{\"x\":{\"a\":[]},\"b\":0,\"x\":1}" };
    static const char *good[] = { "0", "-0", "1.5e+3", "\"\"", "[]", "{}", " [ ] ", "{\"a\":{\"a\":1},\"b\":[{\"a\":2},{\"a\":3}]}",
        "\"\\ud83d\\ude00\"", "\"\xf0\x9f\x98\x80\"", "[null,true,false]", "{\"\":0}" };
    size_t i;
    char deep[64];
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        int r = parse(bad[i], strlen(bad[i]));
        if (r != MCP_JSON_SYNTAX) printf("accepted: %s\n", bad[i]);
        CHECK(r == MCP_JSON_SYNTAX);
    }
    for (i = 0; i < sizeof good / sizeof *good; i++) CHECK(parse(good[i], strlen(good[i])) == MCP_JSON_OK);
    CHECK(parse("\"a\0b\"", 5) == MCP_JSON_SYNTAX);
    memset(deep, '[', 16); memset(deep + 16, ']', 16);
    CHECK(parse(deep, 32) == MCP_JSON_OK);
    memset(deep, '[', 17); memset(deep + 17, ']', 17);
    CHECK(parse(deep, 34) == MCP_JSON_LIMIT);
    CHECK(mcp_json_parse("[1,2]", 5, N, 2, &D) == MCP_JSON_LIMIT);

    CHECK(P("{\"k\\u0000\":[1,[2]],\"\\u00e9\":\"\\ud83d\\ude00\\n\"}") == 0);
    CHECK(mcp_json_get(&D, 0, "k") == -1);
    i = (size_t)mcp_json_get(&D, 0, "\xc3\xa9");
    CHECK(mcp_json_str_eq(&D, (int)i, "\xf0\x9f\x98\x80\n", 5));
    CHECK(mcp_json_str_chars(&D, (int)i) == 2);
    CHECK(mcp_json_str_copy(&D, (int)i, deep, 4) == -1);
}

static void t_int(void)
{
    static const struct { const char *s; int r; int64_t v; } k[] = {
        { "0", 0, 0 }, { "-0.0e5", 0, 0 }, { "1.0", 0, 1 }, { "1e2", 0, 100 }, { "120e-1", 0, 12 }, { "1.50e1", 0, 15 },
        { "1.5", 1, 0 }, { "1e-1", 1, 0 }, { "100e-3", 1, 0 }, { "0.001e3", 0, 1 }, { "10.0", 0, 10 }, { "-12", 0, -12 },
        { "9223372036854775807", 0, INT64_MAX }, { "9223372036854775808", 2, 0 }, { "-9223372036854775808", 0, INT64_MIN },
        { "-9223372036854775809", 3, 0 }, { "1e18", 0, 1000000000000000000 }, { "1e19", 2, 0 }, { "1e999999999999", 2, 0 },
        { "1e-999999999999", 1, 0 }, { "0e999999999999", 0, 0 }, { "0.0000000000000000000000001e25", 0, 1 },
        { "1000000000000000000000000e-24", 0, 1 } };
    size_t i;
    for (i = 0; i < sizeof k / sizeof *k; i++) {
        int64_t v = 0;
        int r;
        CHECK(parse(k[i].s, strlen(k[i].s)) == 0);
        r = mcp_json_int(&D, 0, &v);
        if (r != k[i].r || (!r && v != k[i].v)) printf("int %s -> %d %lld\n", k[i].s, r, (long long)v);
        CHECK(r == k[i].r && (r || v == k[i].v));
    }
}

static void t_writer(void)
{
    char b[128];
    mcp_writer w;
    size_t cap;
    mcp_w_init(&w, b, sizeof b);
    mcp_w_obj(&w); mcp_w_key(&w, "a\"\\\n"); mcp_w_arr(&w); mcp_w_int(&w, INT64_MIN); mcp_w_int(&w, 0); mcp_w_null(&w);
    mcp_w_arr_end(&w); mcp_w_key(&w, "l"); mcp_w_latin1(&w, "\xe9\xff", 2); mcp_w_obj_end(&w);
    CHECK(!w.err && w.depth == 0 && parse(b, w.len) == 0);
    CHECK(w.len == strlen("{\"a\\\"\\\\\\u000a\":[-9223372036854775808,0,null],\"l\":\"\xc3\xa9\xc3\xbf\"}"));
    for (cap = 0; cap < 20; cap++) {
        char *h = malloc(cap ? cap : 1);
        mcp_w_init(&w, h, cap);
        mcp_w_arr(&w); mcp_w_cstr(&w, "0123456789012345678901"); mcp_w_arr_end(&w);
        CHECK(w.err == MCP_W_FULL);
        free(h);
    }
#define MISUSE(x) mcp_w_init(&w, b, sizeof b); x; CHECK(w.err == MCP_W_MISUSE)
    MISUSE(mcp_w_obj_end(&w));
    MISUSE(mcp_w_obj(&w); mcp_w_int(&w, 1));
    MISUSE(mcp_w_obj(&w); mcp_w_arr_end(&w));
    MISUSE(mcp_w_obj(&w); mcp_w_key(&w, "a"); mcp_w_obj_end(&w));
    MISUSE(mcp_w_obj(&w); mcp_w_key(&w, "a"); mcp_w_key(&w, "b"));
    MISUSE(mcp_w_arr(&w); mcp_w_key(&w, "a"));
    MISUSE(mcp_w_int(&w, 1); mcp_w_int(&w, 2));
    mcp_w_init(&w, b, sizeof b); mcp_w_str(&w, "\xe9", 1);
    CHECK(w.err == MCP_W_BAD_UTF8);
}

static void t_schema(void)
{
    static const char *bad[] = { "true", "{}", "{\"type\":\"array\"}", "{\"type\":[\"object\"]}",
        "{\"type\":\"object\",\"$ref\":\"#\"}", "{\"type\":\"object\",\"allOf\":[]}",
        "{\"type\":\"object\",\"patternProperties\":{}}", "{\"type\":\"object\",\"minimum\":1}",
        "{\"type\":\"object\",\"$schema\":\"http://json-schema.org/draft-07/schema#\"}",
        "{\"type\":\"object\",\"additionalProperties\":{\"type\":\"string\"}}",
        "{\"type\":\"object\",\"required\":[\"a\",\"a\"]}",
        "{\"type\":\"object\",\"properties\":{\"a\":true}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"pattern\":\"x\"}}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"}}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"number\",\"minimum\":0}}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"enum\":[]}}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"minLength\":-1}}}",
        "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"integer\",\"maximum\":1.5}}}" };
    size_t i;
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(parse(bad[i], strlen(bad[i])) == 0);
        if (!mcp_schema_check(&D)) printf("schema accepted: %s\n", bad[i]);
        CHECK(mcp_schema_check(&D) != NULL);
    }
    {
        mcp_tool dup = fx_tools[1], nm = fx_tools[1];
        mcp_node sn[8];
        dup.schema_nodes = nm.schema_nodes = sn;
        dup.schema_cap = nm.schema_cap = 8;
        CHECK(mcp_server_add_tool(&fx, &dup) != NULL);
        nm.name = "a b";
        CHECK(mcp_server_add_tool(&fx, &nm) != NULL);
        nm.name = "small";
        nm.schema_cap = 2;
        CHECK(mcp_server_add_tool(&fx, &nm) != NULL);
    }
}

#define META "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}"
#define REQ(m, p) "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"" m "\",\"params\":{" META p "}}"
#define CALL(n, a) REQ("tools/call", ",\"name\":\"" n "\",\"arguments\":" a)

static char out[16384];
static size_t out_len;
static int code, isErr, st;

static mcp_span sp(const char *s) { mcp_span r; r.p = s; r.n = s ? strlen(s) : 0; return r; }

static void decode(void)
{
    int64_t v;
    int e;
    code = 0;
    isErr = -1;
    if (!out_len) return;
    if (mcp_json_parse(out, out_len, N, 512, &D)) { CHECK(!"response is JSON"); return; }
    CHECK(mcp_json_str_eq(&D, mcp_json_get(&D, 0, "jsonrpc"), "2.0", 3));
    e = mcp_json_get(&D, 0, "error");
    CHECK((e < 0) != (mcp_json_get(&D, 0, "result") < 0));
    if (e >= 0 && mcp_json_int(&D, mcp_json_get(&D, e, "code"), &v) == 0) code = (int)v;
    e = mcp_json_get(&D, mcp_json_get(&D, 0, "result"), "isError");
    if (e >= 0) isErr = D.nodes[e].type == MCP_J_TRUE;
}

static void send_h(const char *body, const char *ver, const char *meth, const char *name)
{
    mcp_meta m;
    m.version = sp(ver); m.method = sp(meth); m.name = sp(name);
    st = mcp_server_handle(&fx, &m, NULL, body, strlen(body), out, sizeof out, &out_len);
    decode();
}

static void sendn(const char *body)       /* no mirrored headers */
{
    st = mcp_server_handle(&fx, NULL, NULL, body, strlen(body), out, sizeof out, &out_len);
    decode();
}

static int has(const char *s)
{
    size_t n = strlen(s), i;
    for (i = 0; i + n <= out_len; i++) if (!memcmp(out + i, s, n)) return 1;
    return 0;
}

#define EXPECT(s, c) CHECK(st == (s) && code == (c))
#define DUAL (!fx.no_legacy)

static void t_envelope(void)
{
    sendn("{"); EXPECT(400, -32700); CHECK(!has("\"id\""));
    sendn("[]"); EXPECT(400, -32600);
    sendn("[" REQ("tools/list", "") "]"); EXPECT(400, -32600);
    sendn("{\"jsonrpc\":\"1.0\",\"id\":1,\"method\":\"x\"}"); EXPECT(400, -32600);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"tools/list\"}"); EXPECT(400, -32600); CHECK(!has("\"id\""));
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1.5,\"method\":\"tools/list\"}"); EXPECT(400, -32600);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":[],\"method\":\"tools/list\"}"); EXPECT(400, -32600);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}"); EXPECT(400, -32600);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":[]}"); EXPECT(400, -32602);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
    if (DUAL) { EXPECT(200, 0); CHECK(has("list_volumes") && !has("resultType")); }   /* legacy now */
    else { EXPECT(400, -32602); CHECK(has("\"id\":1")); }
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\"}}}");
    EXPECT(400, -32602);
    sendn("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}");
    CHECK(st == 202 && out_len == 0);
    fx_calls = 0;
    sendn("{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"params\":{" META ",\"name\":\"echo\",\"arguments\":{\"n\":1}}}");
    EXPECT(400, -32600); CHECK(fx_calls == 0);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":\"a\\\"\\u00e9\",\"method\":\"tools/list\",\"params\":{" META "}}");
    EXPECT(200, 0); CHECK(has("\"id\":\"a\\\"\\u00e9\""));
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"1900-01-01\"}}}");
    EXPECT(400, -32022);
    CHECK(has(DUAL ? "\"supported\":[\"2026-07-28\",\"2025-11-25\"],\"requested\":\"1900-01-01\""
                   : "\"supported\":[\"2026-07-28\"],\"requested\":\"1900-01-01\""));
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\"}}");
    if (DUAL) { EXPECT(200, 0); CHECK(has("\"protocolVersion\":\"2025-11-25\"")); }
    else CHECK(st == 400 && has("2026-07-28"));
    sendn(REQ("subscriptions/listen", "")); EXPECT(404, -32601);
    sendn(REQ("nope", "")); EXPECT(404, -32601);
}

static void t_methods(void)
{
    sendn(REQ("server/discover", "")); EXPECT(200, 0);
    CHECK(has(DUAL ? "\"supportedVersions\":[\"2026-07-28\",\"2025-11-25\"]" : "\"supportedVersions\":[\"2026-07-28\"]") &&
          has("\"resultType\":\"complete\"") && has("\"ttlMs\":0"));
    CHECK(has("\"cacheScope\":\"private\"") && has("\"tools\":{}") && has("serverInfo"));
    sendn(REQ("tools/list", "")); EXPECT(200, 0); CHECK(has("\"name\":\"list_volumes\"") && has("\"ttlMs\":0"));
    sendn(REQ("tools/list", ",\"cursor\":\"x\"")); EXPECT(200, -32602);
    sendn(CALL("list_volumes", "{}")); EXPECT(200, 0); CHECK(isErr == 0);
    CHECK(has("\"structuredContent\":{\"volumes\":[\"Caf\xc3\xa9\",\"Work\"]}"));
    CHECK(has("\"text\":\"{\\\"volumes\\\":[\\\"Caf\xc3\xa9\\\""));
    sendn(REQ("tools/call", ",\"name\":\"list_volumes\"")); EXPECT(200, 0); CHECK(isErr == 0);
    sendn(CALL("list_volumes", "{\"x\":1}")); CHECK(st == 200 && isErr == 1);
    sendn(CALL("list_volumes", "[]")); EXPECT(400, -32602);
    sendn(CALL("nope", "{}")); EXPECT(200, -32602);
    sendn(REQ("tools/call", ",\"name\":1")); EXPECT(400, -32602);
    sendn(CALL("fail", "{}")); CHECK(st == 200 && isErr == 1 && has("device not mounted") && !has("structuredContent"));
    sendn(CALL("hidden", "{}")); EXPECT(200, -32602);
    sendn(REQ("tools/list", "")); CHECK(!has("hidden"));
    sendn(CALL("test_simple_text", "{}")); EXPECT(200, 0);
    CHECK(isErr == 0 && !has("structuredContent") && has("\"content\":[{\"type\":\"text\",\"text\":\"This is a simple text response for testing.\"}]"));
    sendn(CALL("bad", "{}")); EXPECT(500, -32603);
    sendn(CALL("huge", "{}")); CHECK(st == 200 && isErr == 1 && has("exceeds"));
    {
        static const struct { const char *a; int bad; } k[] = {
            { "{\"n\":1}", 0 }, { "{\"n\":1.0}", 0 }, { "{\"n\":1e1}", 0 }, { "{}", 1 }, { "{\"n\":1.5}", 1 }, { "{\"n\":11}", 1 },
            { "{\"n\":-6}", 1 }, { "{\"n\":-5}", 0 }, { "{\"n\":99999999999999999999}", 1 }, { "{\"n\":-99999999999999999999}", 1 }, { "{\"n\":\"1\"}", 1 },
            { "{\"n\":1,\"x\":0}", 1 }, { "{\"\\u006e\":1}", 0 }, { "{\"n\":1,\"s\":\"a\"}", 0 }, { "{\"n\":1,\"s\":\"\xc3\xa9\xc3\xa9\"}", 0 },
            { "{\"n\":1,\"s\":\"abcd\"}", 1 }, { "{\"n\":1,\"s\":\"b\"}", 1 }, { "{\"n\":1,\"s\":\"\"}", 1 }, { "{\"n\":1,\"l\":[]}", 1 },
            { "{\"n\":1,\"l\":[true]}", 0 }, { "{\"n\":1,\"l\":[true,1]}", 1 }, { "{\"n\":1,\"l\":[true,true,true]}", 1 },
            { "{\"n\":1,\"f\":1.5}", 0 }, { "{\"n\":1,\"f\":null}", 1 } };
        size_t i;
        for (i = 0; i < sizeof k / sizeof *k; i++) {
            char b[512];
            sprintf(b, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{" META ",\"name\":\"echo\",\"arguments\":%s}}", k[i].a);
            fx_calls = 0;
            sendn(b);
            if (isErr != k[i].bad) printf("args %s -> %d\n", k[i].a, isErr);
            CHECK(st == 200 && isErr == k[i].bad && fx_calls == !k[i].bad);
        }
    }
}

static void t_headers(void)
{
    const char *L = REQ("tools/list", ""), *C = CALL("list_volumes", "{}"), *V = "2026-07-28";
    send_h(L, V, "tools/list", NULL); EXPECT(200, 0);
    send_h(L, NULL, "tools/list", NULL); EXPECT(400, -32020);
    send_h(L, V, NULL, NULL); EXPECT(400, -32020);
    send_h(L, V, "Tools/list", NULL); EXPECT(400, -32020);
    send_h(L, V, "tools/call", NULL); EXPECT(400, -32020);
    send_h(L, "2025-11-25", "tools/list", NULL); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "list_volumes"); EXPECT(200, 0);
    send_h(C, V, "tools/call", NULL); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "echo"); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "=?base64?bGlzdF92b2x1bWVz?="); EXPECT(200, 0);
    send_h(C, V, "tools/call", "=?base64?bGlzdF92b2x1bWV6?="); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "=?base64?bGlzdF92b2x1bWV?="); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "=?base64?====?="); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "=?base64?" "?="); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "=?base64?="); EXPECT(400, -32020);
    send_h(C, V, "tools/call", "list_volumes\x80"); EXPECT(400, -32020);
    send_h(CALL("=?base64?literal?=", "{}"), V, "tools/call", "=?base64?PT9iYXNlNjQ/bGl0ZXJhbD89?="); EXPECT(200, -32602);
    /* url-safe alphabet is not base64 here */
    send_h(CALL("=?base64?literal?=", "{}"), V, "tools/call", "=?base64?PT9iYXNlNjQ_bGl0ZXJhbD89?="); EXPECT(400, -32020);
    /* data after padding; a lax decoder would read "a`" */
    send_h(CALL("a`", "{}"), V, "tools/call", "=?base64?YW=x?="); EXPECT(400, -32020);
    send_h("{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"initialize\",\"params\":{}}", NULL, NULL, NULL);
    if (DUAL) EXPECT(200, -32602);              /* legacy: protocolVersion is required */
    else CHECK(st == 400 && has("2026-07-28"));
}

static const char *hosts[] = { "127.0.0.1:8080", "localhost:8080", NULL };
static const char *origins[] = { "http://localhost:6274", NULL };
static const mcp_http_config cfg = { "/mcp", origins, hosts, 1000, NULL };

static int http(const char *s)
{
    size_t n = strlen(s);
    char *h = malloc(n);
    mcp_http_req q;
    long e;
    int r;
    memcpy(h, s, n);
    e = mcp_http_head_end(h, n);
    r = e <= 0 ? (int)e - 1000 : mcp_http_parse(&cfg, h, (size_t)e, &q);
    free(h);
    return r;
}

#define H0 "POST /mcp HTTP/1.1\r\n"
#define HH "Host: localhost:8080\r\n"
#define HC "Content-Type: application/json\r\n"
#define HL "Content-Length: 5\r\n"
#define OK_ H0 HH HC HL
#define E_ "\r\n"

static void t_http(void)
{
    char h[MCP_HTTP_HEAD_MAX];
    int s;
    CHECK(http(OK_ E_) == 0);
    CHECK(http(H0 "hOST:localhost:8080  \r\n" "content-type: Application/JSON ; charset=utf-8\r\n" HL E_) == 0);
    CHECK(http(OK_) == -1000);
    CHECK(http("POST /mcp HTTP/1.1\nHost: x\n\n") == -1001);
    CHECK(http("POST /mcp HTTP/1.1\rX\r\n") == -1001);
    CHECK(http("\r\n\r\n") == -1001);
    CHECK(http("POST /mcp\r\n" HH E_) == 400);
    CHECK(http("POST  /mcp HTTP/1.1\r\n" HH E_) == 400);
    CHECK(http("POST /mcp HTTP/1.0\r\n" HH HC HL E_) == 505);
    CHECK(http("GET /mcp HTTP/1.1\r\n" HH E_) == 405);
    CHECK(http("DELETE /mcp HTTP/1.1\r\n" HH E_) == 405);
    CHECK(http("POST /mcp/ HTTP/1.1\r\n" HH HC HL E_) == 404);
    CHECK(http("POST /mcp?codemode=false HTTP/1.1\r\n" HH HC HL E_) == 0);   /* a query is ignored */
    CHECK(http("POST /mcp? HTTP/1.1\r\n" HH HC HL E_) == 0);
    CHECK(http("POST /mcp/?a=b HTTP/1.1\r\n" HH HC HL E_) == 404);
    CHECK(http("POST /mcpx?a=b HTTP/1.1\r\n" HH HC HL E_) == 404);
    CHECK(http("POST ?/mcp HTTP/1.1\r\n" HH HC HL E_) == 404);
    CHECK(http(H0 HC HL E_) == 400);
    CHECK(http(H0 HH HH HC HL E_) == 400);
    CHECK(http(H0 "Host: evil.example\r\n" HC HL E_) == 403);
    CHECK(http(OK_ "Origin: http://localhost:6274\r\n" E_) == 0);
    CHECK(http(OK_ "Origin: http://evil.example\r\n" E_) == 403);
    CHECK(http(OK_ "Origin: http://127.0.0.1:8080\r\n" E_) == 0);
    CHECK(http(OK_ "Origin: https://127.0.0.1:8080\r\n" E_) == 403);
    CHECK(http(OK_ "Origin: http://\r\n" E_) == 403);
    CHECK(http(OK_ "Origin: null\r\n" E_) == 403);
    CHECK(http(OK_ "Origin:\r\n" E_) == 403);
    CHECK(http(H0 HH HL E_) == 415);
    CHECK(http(H0 HH "Content-Type: text/plain\r\n" HL E_) == 415);
    CHECK(http(OK_ "Accept: application/json, text/event-stream\r\n" E_) == 0);
    CHECK(http(OK_ "Accept: text/html;q=1 , */*;q=0.1\r\n" E_) == 0);
    CHECK(http(OK_ "Accept: text/event-stream\r\n" E_) == 406);
    CHECK(http(H0 HH HC E_) == 411);
    CHECK(http(OK_ HL E_) == 400);
    CHECK(http(OK_ "Transfer-Encoding: chunked\r\n" E_) == 400);
    CHECK(http(H0 HH HC "Transfer-Encoding: chunked\r\n" E_) == 501);
    CHECK(http(H0 HH HC "Content-Length: +5\r\n" E_) == 400);
    CHECK(http(H0 HH HC "Content-Length: 5, 5\r\n" E_) == 400);
    CHECK(http(H0 HH HC "Content-Length:\r\n" E_) == 400);
    CHECK(http(H0 HH HC "Content-Length: 1000\r\n" E_) == 0);
    CHECK(http(H0 HH HC "Content-Length: 1001\r\n" E_) == 413);
    CHECK(http(H0 HH HC "Content-Length: 99999999999999999999999999\r\n" E_) == 413);
    CHECK(http(OK_ "X : y\r\n" E_) == 400);
    CHECK(http(OK_ " folded\r\n" E_) == 400);
    CHECK(http(OK_ "X: a\r\n\tb\r\n" E_) == 400);
    CHECK(http(OK_ "X: a\001\r\n" E_) == 400);
    CHECK(http(OK_ "Mcp-Method: a\r\nMCP-METHOD: b\r\n" E_) == 400);
    CHECK(http(OK_ "Expect: 100-continue\r\n" E_) == 0);
    CHECK(http(OK_ "Expect: x\r\n" E_) == 417);
    {
        char big[2048] = OK_;
        for (s = 0; s < 60; s++) strcat(big, "X: y\r\n");
        strcat(big, E_);
        CHECK(http(big) == 431);
    }
    for (s = 100; s < 600; s++) {
        size_t n = mcp_http_head(h, s, (size_t)-1);
        CHECK(n < MCP_HTTP_HEAD_MAX && !memcmp(h + n - 4, "\r\n\r\n", 4));
    }
}

/* ADR 015: the Bearer check of the endpoint's HTTP policy. */
static const char *const tok = "s3cret-Token_0123456789.~+/==";
static int http_auth(const char *s)
{
    mcp_http_config c = cfg;
    size_t n = strlen(s);
    char *h = malloc(n);
    mcp_http_req q;
    long e;
    int r;
    c.bearer = tok;
    memcpy(h, s, n);
    e = mcp_http_head_end(h, n);
    r = e <= 0 ? (int)e - 1000 : mcp_http_parse(&c, h, (size_t)e, &q);
    free(h);
    return r;
}

static void t_auth(void)
{
    char h[MCP_HTTP_HEAD_MAX];
    size_t n;
    mcp_span a;
    CHECK(mcp_http_token_ok(tok));
    CHECK(!mcp_http_token_ok(NULL));
    CHECK(!mcp_http_token_ok("short-token-15c"));                   /* 15 */
    CHECK(mcp_http_token_ok("exactly-16-chars"));
    CHECK(!mcp_http_token_ok("has space inside the token"));
    CHECK(!mcp_http_token_ok("abcdefghijklmnop=q"));                /* = only at the end */
    CHECK(!mcp_http_token_ok("================"));
    CHECK(!mcp_http_token_ok("abcdefghijklmnop\r\nX-Injected: 1")); /* no header injection */
    {
        char big[MCP_TOKEN_MAX + 2];
        memset(big, 'a', sizeof big - 1);
        big[sizeof big - 1] = 0;
        CHECK(!mcp_http_token_ok(big));
        big[MCP_TOKEN_MAX] = 0;
        CHECK(mcp_http_token_ok(big));
    }
    a.p = "Bearer s3cret-Token_0123456789.~+/=="; a.n = strlen(a.p);
    CHECK(mcp_http_bearer_ok(tok, a));
    a.p = "bEaReR s3cret-Token_0123456789.~+/=="; a.n = strlen(a.p);
    CHECK(mcp_http_bearer_ok(tok, a));                              /* the scheme is case-insensitive */
    a.p = "Bearer s3cret-Token_0123456789.~+/="; a.n = strlen(a.p);
    CHECK(!mcp_http_bearer_ok(tok, a));                             /* a prefix */
    a.p = "Bearer s3cret-Token_0123456789.~+/===="; a.n = strlen(a.p);
    CHECK(!mcp_http_bearer_ok(tok, a));                             /* longer */
    a.p = "Bearer S3cret-Token_0123456789.~+/=="; a.n = strlen(a.p);
    CHECK(!mcp_http_bearer_ok(tok, a));                             /* the token is case-sensitive */
    a.p = "Basic s3cret-Token_0123456789.~+/=="; a.n = strlen(a.p);
    CHECK(!mcp_http_bearer_ok(tok, a));
    a.p = NULL; a.n = 0;
    CHECK(!mcp_http_bearer_ok(tok, a));
    /* in the policy: after Host and Origin, before path and method */
    CHECK(http_auth(OK_ "Authorization: Bearer s3cret-Token_0123456789.~+/==\r\n" E_) == 0);
    CHECK(http_auth(OK_ E_) == 401);
    CHECK(http_auth(OK_ "Authorization: Bearer wrong-token-0123456789\r\n" E_) == 401);
    CHECK(http_auth(OK_ "Authorization: Bearer x\r\nAuthorization: Bearer y\r\n" E_) == 400);   /* duplicate */
    CHECK(http_auth("GET /other HTTP/1.1\r\n" HH E_) == 401);    /* no path or method learnt */
    CHECK(http_auth("DELETE /mcp HTTP/1.1\r\n" HH E_) == 401);
    CHECK(http_auth("GET /mcp HTTP/1.1\r\n" HH "Authorization: Bearer s3cret-Token_0123456789.~+/==\r\n" E_) == 405);
    CHECK(http_auth(H0 "Host: evil:8080\r\n" HC HL E_) == 403);   /* Host first: rebinding is not auth */
    n = mcp_http_head(h, 401, 0);
    h[n] = 0;
    CHECK(strstr(h, "HTTP/1.1 401 Unauthorized\r\n") && strstr(h, "WWW-Authenticate: Bearer realm=\"mcp\"\r\n") &&
          !strstr(h, tok));
}

/* Every output and node budget must give either a whole answer or none. */
static void t_budgets(void)
{
    static const char *b[] = { REQ("server/discover", ""), REQ("tools/list", ""), CALL("list_volumes", "{}"), CALL("huge", "{}"), CALL("test_simple_text", "{}") };
    size_t i, cap;
    int full = fx.node_cap;
    for (i = 0; i < 5; i++) {
        for (cap = 0; cap < 3000; cap += cap < 1000 ? 97 : 1) {
            char *h = malloc(cap ? cap : 1);
            st = mcp_server_handle(&fx, NULL, NULL, b[i], strlen(b[i]), h, cap, &out_len);
            CHECK(out_len <= cap && (cap >= MCP_MIN_OUT ? out_len > 0 : st == 500));
            memcpy(out, h, out_len);
            decode();
            free(h);
        }
        for (fx.node_cap = 0; fx.node_cap < 40; fx.node_cap++) { sendn(b[i]); CHECK(st == 200 || code == -32600); }
        fx.node_cap = full;
    }
}

/* ---- ISSUE-0021: the legacy era ---- */
#define LREQ(m, p) "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"" m "\",\"params\":{" p "}}"
#define LCALL(n, a) LREQ("tools/call", "\"name\":\"" n "\",\"arguments\":" a)

static void t_legacy(void)
{
    mcp_span id = sp("1");
    fx.no_legacy = 0;
    sendn(LREQ("initialize", "\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"c\",\"version\":\"1\"}"));
    EXPECT(200, 0);
    CHECK(has("\"protocolVersion\":\"2025-11-25\"") && has("\"capabilities\":{\"tools\":{}}"));
    CHECK(has("\"serverInfo\":{\"name\":\"fixture\",\"version\":\"0.0\"}") && has("\"instructions\":\"Test server.\""));
    CHECK(!has("resultType") && !has("io.modelcontextprotocol"));
    sendn(LREQ("initialize", "\"protocolVersion\":\"2025-06-18\""));      /* an older one: ours is the answer */
    EXPECT(200, 0); CHECK(has("\"protocolVersion\":\"2025-11-25\""));
    sendn(LREQ("initialize", "\"protocolVersion\":5")); EXPECT(200, -32602);
    sendn("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}"); CHECK(st == 202 && out_len == 0);
    sendn(LREQ("ping", "")); EXPECT(200, 0); CHECK(out_len == 36 && !memcmp(out, "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}", 36));
    sendn(REQ("ping", "")); EXPECT(404, -32601);                          /* removed in the modern era */
    sendn(LREQ("tools/list", "")); EXPECT(200, 0);
    CHECK(has("\"name\":\"list_volumes\"") && !has("resultType") && !has("ttlMs") && !has("cacheScope") && !has("serverInfo"));
    CHECK(out_len > 30 && !memcmp(out, "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"tools\":[", 30));
    sendn(LREQ("tools/list", "\"cursor\":\"x\"")); EXPECT(200, -32602);
    sendn(LCALL("list_volumes", "{}")); EXPECT(200, 0); CHECK(isErr == 0 && !has("resultType"));
    CHECK(has("\"result\":{\"structuredContent\":{\"volumes\":[\"Caf\xc3\xa9\",\"Work\"]}") && has("\"content\":[{\"type\":\"text\""));
    sendn(LCALL("test_simple_text", "{}")); EXPECT(200, 0);
    CHECK(has("\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"This is a simple text response for testing.\"}],\"isError\":false}"));
    fx_calls = 0;
    sendn(LCALL("echo", "{\"n\":11}")); CHECK(st == 200 && isErr == 1 && fx_calls == 0);
    sendn(LCALL("nope", "{}")); EXPECT(200, -32602);
    sendn(LCALL("fail", "{}")); CHECK(st == 200 && isErr == 1 && !has("resultType"));
    sendn(LCALL("bad", "{}")); EXPECT(200, -32603);                       /* a legacy error goes in a 200 */
    sendn(LREQ("server/discover", "")); EXPECT(200, -32601);
    sendn(LREQ("nope", "")); EXPECT(200, -32601);
    /* headers: 2025-11-25 or none is legacy, the modern one keeps the modern rules, another is refused */
    send_h(LREQ("tools/list", ""), "2025-11-25", NULL, NULL); EXPECT(200, 0); CHECK(!has("resultType"));
    send_h(LREQ("tools/list", ""), NULL, NULL, NULL); EXPECT(200, 0);
    send_h(LCALL("list_volumes", "{}"), "2025-11-25", "tools/list", "echo"); EXPECT(200, 0); CHECK(isErr == 0);
    send_h(LREQ("tools/list", ""), "2025-06-18", NULL, NULL); EXPECT(400, -32022);
    CHECK(has("\"supported\":[\"2026-07-28\",\"2025-11-25\"],\"requested\":\"2025-06-18\""));
    send_h(LREQ("tools/list", ""), "2026-07-28", "tools/list", NULL); EXPECT(400, -32602);   /* as before */
    /* modern keys decide: one alone is a modern error; the legacy version in _meta is not served there */
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/clientCapabilities\":{}}}}");
    EXPECT(400, -32602);
    sendn("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2025-11-25\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}");
    EXPECT(400, -32022);
    sendn(LREQ("tools/list", "\"_meta\":{\"progressToken\":3}")); EXPECT(200, 0);   /* other _meta keys stay legacy */
    /* a deferred answer is shaped for its era */
    CHECK(mcp_server_complete(&fx, id, 1, sp("[1,2]"), 0, out, sizeof out, &out_len) == 200); decode();
    CHECK(out_len && !has("structuredContent") && has("\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"[1,2]\"}],\"isError\":false}"));
    CHECK(mcp_server_complete(&fx, id, 1, sp(" 7 "), 0, out, sizeof out, &out_len) == 200); decode();
    CHECK(has("\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"7\"}],\"isError\":false}"));
    CHECK(mcp_server_complete(&fx, id, 1, sp("{\"a\":1}"), 0, out, sizeof out, &out_len) == 200); decode();
    CHECK(has("\"result\":{\"structuredContent\":{\"a\":1}") && !has("resultType"));
    CHECK(mcp_server_complete(&fx, id, 0, sp("[1,2]"), 0, out, sizeof out, &out_len) == 200); decode();
    CHECK(has("\"structuredContent\":[1,2]") && has("\"resultType\":\"complete\""));
    CHECK(mcp_server_complete(&fx, id, 1, sp("oops"), 1, out, sizeof out, &out_len) == 200); decode();
    CHECK(isErr == 1 && !has("resultType"));
    /* modern only: initialize refused as before */
    fx.no_legacy = 1;
    sendn(LREQ("initialize", "\"protocolVersion\":\"2025-11-25\"")); CHECK(st == 400 && has("2026-07-28"));
    sendn(LREQ("ping", "")); CHECK(st == 400);
    fx.no_legacy = 0;
}

/* Every modern request: the same bytes from a dual-era server as from a modern-only one, except
 * the lists of versions served, which name 2025-11-25 too. */
static void t_parity_modern(void)
{
    static const char *const bodies[] = {
        REQ("server/discover", ""), REQ("tools/list", ""), REQ("tools/list", ",\"cursor\":\"x\""),
        CALL("list_volumes", "{}"), CALL("list_volumes", "{\"x\":1}"), CALL("list_volumes", "[]"), CALL("nope", "{}"),
        CALL("fail", "{}"), CALL("hidden", "{}"), CALL("test_simple_text", "{}"), CALL("bad", "{}"), CALL("huge", "{}"),
        CALL("echo", "{\"n\":1}"), CALL("echo", "{\"n\":1.5}"), REQ("ping", ""), REQ("nope", ""), REQ("initialize", ""),
        REQ("subscriptions/listen", ""),
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"1900-01-01\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\"}}}",
        "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"params\":{" META ",\"name\":\"echo\",\"arguments\":{\"n\":1}}}",
    };
    static const char *const hdr[][3] = {
        { "2026-07-28", "tools/list", NULL }, { NULL, "tools/list", NULL }, { "2026-07-28", NULL, NULL },
        { "2026-07-28", "tools/call", NULL }, { "2025-11-25", "tools/list", NULL }, { "1900-01-01", "tools/list", NULL },
    };
    static char a[16384];
    size_t i, k, an;
    int sa;
    for (i = 0; i < sizeof bodies / sizeof *bodies + sizeof hdr / sizeof *hdr; i++) {
        int with = i >= sizeof bodies / sizeof *bodies;
        const char *b = with ? REQ("tools/list", "") : bodies[i];
        for (k = 0; k < 2; k++) {
            fx.no_legacy = !k;
            if (with) send_h(b, hdr[i - sizeof bodies / sizeof *bodies][0], hdr[i - sizeof bodies / sizeof *bodies][1], NULL);
            else sendn(b);
            if (!k) { memcpy(a, out, out_len); an = out_len; sa = st; }
        }
        {   /* drop the one difference allowed: ,"2025-11-25" in a list of versions */
            static const char extra[] = ",\"2025-11-25\"";
            size_t j, n = sizeof extra - 1;
            for (j = 0; j + n <= out_len; j++)
                if (!memcmp(out + j, extra, n)) { memmove(out + j, out + j + n, out_len - j - n); out_len -= n; break; }
        }
        if (!(sa == st && an == out_len && !memcmp(a, out, an))) printf("parity %lu: %.*s\n   vs %.*s\n", (unsigned long)i, (int)an, a, (int)out_len, out);
        CHECK(sa == st && an == out_len && !memcmp(a, out, an));
    }
    fx.no_legacy = 0;
}

int main(void)
{
    CHECK(fx_init(8) == NULL);
    t_json(); t_int(); t_writer(); t_schema();
    fx.no_legacy = 1;                           /* modern only: exactly as before ISSUE-0021 */
    t_envelope(); t_methods(); t_headers();
    fx.no_legacy = 0;                           /* dual-era, the default */
    t_envelope(); t_methods(); t_headers(); t_legacy(); t_parity_modern();
    t_http(); t_auth(); t_budgets();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
