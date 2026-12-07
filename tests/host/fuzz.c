/* Deterministic mutation fuzzer; run under ASan/UBSan. fuzz [iterations] [seed] */
#include "fixture.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

#define M "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{},\"io.modelcontextprotocol/clientInfo\":{\"name\":\"a\",\"version\":\"1\"}}"
static const char *seeds[] = {
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"server/discover\",\"params\":{" M "}}",
    "{\"jsonrpc\":\"2.0\",\"id\":\"x\",\"method\":\"tools/list\",\"params\":{" M "}}",
    "{\"jsonrpc\":\"2.0\",\"id\":-2e3,\"method\":\"tools/call\",\"params\":{" M ",\"name\":\"echo\",\"arguments\":{\"n\":1.0e0,\"s\":\"\\u00e9\\ud83d\\ude00\",\"l\":[true],\"f\":-0.5E-7}}}",
    "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{" M ",\"name\":\"huge\"}}" };
static const char *hseeds[] = {
    "POST /mcp HTTP/1.1\r\nHost: localhost:8080\r\nContent-Type: application/json; charset=utf-8\r\nAccept: application/json, text/event-stream\r\nMCP-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: =?base64?ZWNobw==?=\r\nContent-Length: 120\r\nExpect: 100-continue\r\nOrigin: http://localhost:6274\r\n\r\n" };
static const char *dict[] = { "\"", "\\u0000", "\\ud800", "[", "]", "{", "}", ",", ":", "1e99999999999", "\r\n", "\r", ": ", "\xe9", "null", "\"id\":", "=?base64?", "?=" };

static size_t mutate(char *b, size_t n, size_t cap)
{
    uint32_t k = rnd() % 5;
    while (k--) {
        size_t at = n ? rnd() % n : 0, c;
        switch (rnd() % 5) {
        case 0: if (n) b[at] = (char)rnd(); break;
        case 1: if (n) { c = rnd() % (n - at) + 1; memmove(b + at, b + at + c, n - at - c); n -= c; } break;
        case 2: { const char *d = dict[rnd() % (sizeof dict / sizeof *dict)]; c = strlen(d);
                  if (n + c <= cap) { memmove(b + at + c, b + at, n - at); memcpy(b + at, d, c); n += c; } break; }
        case 3: c = n ? rnd() % (n - at) : 0; if (c && n + c <= cap) { memmove(b + at + c, b + at, n - at); n += c; } break;
        case 4: if (n) b[at] = (char)(b[at] ^ (1 << (rnd() & 7))); break;
        }
    }
    return n;
}

int main(int argc, char **argv)
{
    static const char *hosts[] = { "localhost:8080", NULL }, *origins[] = { "http://localhost:6274", NULL };
    static const mcp_http_config cfg = { "/mcp", origins, hosts, 4096, NULL };
    long i, iters = argc > 1 ? atol(argv[1]) : 200000, ok = 0, head_ok = 0;
    static mcp_node N[4096];
    rs = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 0) | 1u : 0x9e3779b9u;
    if (fx_init(8)) return 2;
    for (i = 0; i < iters; i++) {
        char b[2048], hb[2048], *body, *head, *out;
        const char *s = seeds[rnd() % 4];
        size_t n = strlen(s), hn = strlen(hseeds[0]), cap = 1024 + rnd() % 2048, ol = 0;
        mcp_http_req q;
        mcp_doc d;
        long e;
        int st;
        memcpy(b, s, n); n = mutate(b, n, sizeof b);
        memcpy(hb, hseeds[0], hn); hn = mutate(hb, hn, sizeof hb);
        body = malloc(n ? n : 1); memcpy(body, b, n);
        head = malloc(hn ? hn : 1); memcpy(head, hb, hn);
        out = malloc(cap);
        e = mcp_http_head_end(head, hn);
        memset(&q, 0, sizeof q);
        if (e > 0 && mcp_http_parse(&cfg, head, (size_t)e, &q) == 0) {
            head_ok++;
            mcp_server_handle(&fx, &q.meta, NULL, body, n, out, cap, &ol);
        }
        st = mcp_server_handle(&fx, NULL, NULL, body, n, out, cap, &ol);
        if (st == 200) ok++;
        /* Whatever came in, anything that goes out is strict JSON. */
        if (ol > cap || (ol && mcp_json_parse(out, ol, N, 4096, &d) != MCP_JSON_OK)) {
            printf("bad output at iteration %ld\n%.*s\n", i, (int)n, body);
            return 1;
        }
        free(body); free(head); free(out);
    }
    printf("%ld iterations, %ld answered 200, %ld heads accepted\n", iters, ok, head_ok);
    return 0;
}
