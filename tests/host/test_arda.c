/* The ARDA client's protocol code (ISSUE-0018 P0), on the host: request lines, responses fed whole
 * and a byte at a time, and the fields of records. Transcripts in the shapes of PROTOCOL.md. */
#include "../../src/arda/arda_proto.h"
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int feed(arda_rx *rx, const char *t, int bytewise)
{
    size_t n = strlen(t), i;
    int r = ARDA_MORE;
    if (!bytewise) return arda_rx_feed(rx, t, n);
    for (i = 0; i < n && r == ARDA_MORE; i++) r = arda_rx_feed(rx, t + i, 1);
    return r;
}

struct got { char tag[16], keys[16][24], vals[16][64]; int n; };
static void field(void *ctx, const char *k, size_t kl, const char *v, size_t vl)
{
    struct got *g = ctx;
    if (!k) { snprintf(g->tag, sizeof g->tag, "%.*s", (int)vl, v); return; }
    if (g->n < 16) {
        snprintf(g->keys[g->n], sizeof g->keys[0], "%.*s", (int)kl, k);
        snprintf(g->vals[g->n], sizeof g->vals[0], "%.*s", (int)vl, v);
        g->n++;
    }
}

int main(void)
{
    char buf[512];
    arda_rx rx;
    int bw;
    const char *l;

    CHECK(arda_request_ok("SYSINFO"), "plain request");
    CHECK(arda_request_ok("TASKS aros\ttcp"), "tab is allowed");
    CHECK(!arda_request_ok("PING\nREBOOT"), "a newline would send a second command: refused");
    CHECK(!arda_request_ok("PING\rREBOOT"), "a carriage return: refused");
    CHECK(!arda_request_ok(""), "empty: refused");
    CHECK(!arda_request_ok("TASKS \x80"), "non-printable: refused");
    {
        char longl[300];
        memset(longl, 'A', 256); longl[256] = 0;
        CHECK(arda_request_ok(longl), "256 bytes: allowed");
        longl[256] = 'A'; longl[257] = 0;
        CHECK(!arda_request_ok(longl), "257 bytes: refused");
    }

    for (bw = 0; bw < 2; bw++) {
        arda_rx_init(&rx, buf, sizeof buf);
        CHECK(feed(&rx, "OK PONG\n", bw) == ARDA_DONE && rx.kind == ARDA_OK_LINE && !strcmp(arda_rx_text(&rx), "PONG"),
              "OK line (bytewise %d)", bw);
        arda_rx_init(&rx, buf, sizeof buf);
        CHECK(feed(&rx, "ERR 404 unknown command\r\n", bw) == ARDA_DONE && rx.kind == ARDA_ERR && rx.code == 404 &&
              !strcmp(arda_rx_text(&rx), "unknown command"), "ERR with CRLF (bytewise %d)", bw);
        arda_rx_init(&rx, buf, sizeof buf);
        CHECK(feed(&rx, "OK\nPROTOCOL=1\nAGENT=0.5\n\nUPTIME=12\nEND\n", bw) == ARDA_DONE && rx.kind == ARDA_OK_BODY &&
              rx.lines == 3 && !rx.truncated, "body of three lines, an empty line dropped (bytewise %d)", bw);
        l = arda_rx_line(&rx, NULL);
        CHECK(l && !strcmp(l, "PROTOCOL=1"), "first body line");
        l = arda_rx_line(&rx, arda_rx_line(&rx, l));
        CHECK(l && !strcmp(l, "UPTIME=12") && !arda_rx_line(&rx, l), "last body line, then none");
        arda_rx_init(&rx, buf, sizeof buf);
        CHECK(feed(&rx, "OK\nLOG SEQ=1 TEXT=\"a\"\nEND TRUNCATED\n", bw) == ARDA_DONE && rx.truncated && rx.lines == 1,
              "END TRUNCATED (bytewise %d)", bw);
        arda_rx_init(&rx, buf, sizeof buf);
        CHECK(feed(&rx, "OK\nEND\n", bw) == ARDA_DONE && rx.lines == 0 && !arda_rx_line(&rx, NULL), "empty body (bytewise %d)", bw);
    }
    arda_rx_init(&rx, buf, sizeof buf);
    CHECK(arda_rx_feed(&rx, "HELLO\n", 6) == ARDA_BAD, "an unknown first line is bad");
    arda_rx_init(&rx, buf, sizeof buf);
    CHECK(arda_rx_feed(&rx, "ERR x\n", 6) == ARDA_BAD, "ERR without a code is bad");
    arda_rx_init(&rx, buf, sizeof buf);
    CHECK(arda_rx_feed(&rx, "OK PONG\nOK PONG\n", 16) == ARDA_BAD, "bytes beyond the response are not taken");
    arda_rx_init(&rx, buf, sizeof buf);
    CHECK(arda_rx_feed(&rx, "OK\nA=1\n", 7) == ARDA_MORE && arda_rx_feed(&rx, "", 0) == ARDA_BAD, "closed before END is bad");
    {
        char small[16];
        arda_rx_init(&rx, small, sizeof small);
        CHECK(arda_rx_feed(&rx, "OK\nNAME=a long value\nEND\n", 25) == ARDA_LIMIT, "a response that does not fit: LIMIT");
    }
    {
        struct got g;
        memset(&g, 0, sizeof g);
        CHECK(arda_fields("TASK ADDR=0x1000 NAME=\"AROSTCP net\" STATE=wait PRI=5", field, &g) == 5 && !strcmp(g.tag, "TASK") &&
              g.n == 4 && !strcmp(g.vals[1], "AROSTCP net") && !strcmp(g.keys[2], "STATE"), "a record: tag, quoted value with a blank");
        memset(&g, 0, sizeof g);
        arda_fields("STACK_RELEASE=AROSTCP 4.3 (5.12.2026)", field, &g);
        CHECK(g.n == 1 && !strcmp(g.vals[0], "AROSTCP 4.3 (5.12.2026)"), "a single field whose value has blanks");
        memset(&g, 0, sizeof g);
        arda_fields("DNS=10.0.0.1 USECOUNT=3", field, &g);
        CHECK(g.n == 2 && !strcmp(g.vals[0], "10.0.0.1") && !strcmp(g.vals[1], "3") && !g.tag[0], "two fields, no tag");
        memset(&g, 0, sizeof g);
        arda_fields("ADDR=0x1 SYM=mod:seg:sym+0x10", field, &g);
        CHECK(g.n == 2 && !strcmp(g.vals[1], "mod:seg:sym+0x10"), "a value with ':' and '+'");
        memset(&g, 0, sizeof g);
        arda_fields("NAME=\"a=b\" X=1", field, &g);
        CHECK(g.n == 2 && !strcmp(g.vals[0], "a=b"), "'=' inside quotes stays in the value");
    }
    printf("arda: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
