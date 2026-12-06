/* ISSUE-0018 P0: the ARDA client against the ARDA of the image (arda.script starts it on
 * 127.0.0.1:7777, without CONTROL). Links nothing but src/arda: nothing of MCP. */
#include "../../src/arda/arda_client.h"
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)
static char buf[65536 + 1024];
static int nf;
static char tag[32];
static void count(void *ctx, const char *k, size_t kl, const char *v, size_t vl)
{
    (void)ctx; (void)kl;
    if (!k && !tag[0]) snprintf(tag, sizeof tag, "%.*s", (int)vl, v);
    if (k) nf++;
}
static int cmd(arda_conn *c, const char *line, arda_rx *rx)
{
    arda_rx_init(rx, buf, sizeof buf);
    return arda_command(c, line, rx, 0, 10000);
}
static int lines_with(arda_rx *rx, int *fields)
{
    const char *l = NULL;
    int n = 0;
    nf = 0; tag[0] = 0;
    while ((l = arda_rx_line(rx, l)) != NULL) { arda_fields(l, count, NULL); n++; }
    *fields = nf;
    return n;
}
int main(void)
{
    arda_conn c, d;
    arda_rx rx;
    int fields = 0, n, rc;
    static const char *diag[] = { "VERSION", "STATUS", "SYSINFO", "MEMORY", "TASKS", "LOG STATUS", "NET STATUS",
                                  "NET INTERFACES", "NET ROUTES", "LIBS", "PORTS", "SEMAPHORES" };
    unsigned i;
    rc = arda_connect(&c, 0x7F000001, 7777, 0, 5000);
    CHECK(rc == ARDA_C_OK, "connected to ARDA on 127.0.0.1:7777 (%d)", rc);
    if (rc) return 20;
    CHECK(cmd(&c, "PING", &rx) == ARDA_C_OK && rx.kind == ARDA_OK_LINE && !strcmp(arda_rx_text(&rx), "PONG"), "PING: PONG");
    for (i = 0; i < sizeof diag / sizeof *diag; i++) {
        rc = cmd(&c, diag[i], &rx);
        n = rc == ARDA_C_OK && rx.kind == ARDA_OK_BODY ? lines_with(&rx, &fields) : -1;
        if (rc == ARDA_C_OK && rx.kind == ARDA_OK_LINE) { printf("ok   %s: %s\n", diag[i], arda_rx_text(&rx)); continue; }
        CHECK(n > 0 && fields > 0, "%s: %d lines, %d fields%s%s, truncated %d", diag[i], n, fields, tag[0] ? ", first tag " : "", tag, rx.truncated);
    }
    CHECK(cmd(&c, "PUT RAM:x 1", &rx) == ARDA_C_OK && rx.kind == ARDA_ERR && rx.code == 501,
          "a control command without CONTROL: ERR %d %s", rx.code, arda_rx_text(&rx));
    CHECK(cmd(&c, "NOSUCH", &rx) == ARDA_C_OK && rx.kind == ARDA_ERR && rx.code == 404, "unknown: ERR 404");
    CHECK(cmd(&c, "PING\nREBOOT", &rx) == ARDA_C_BADLINE, "a request carrying a second command: refused here, nothing sent");
    CHECK(cmd(&c, "PING", &rx) == ARDA_C_OK && !strcmp(arda_rx_text(&rx), "PONG"), "the connection is still in step");
    arda_close(&c);

    rc = arda_connect(&d, 0x7F000001, 1, 0, 3000);
    CHECK(rc == ARDA_C_CONNECT, "nothing listening: cannot connect (%d)", rc);
    arda_close(&d);
    /* The host listens on 192.168.166.1:7778, accepts, and never answers (silent_peer in arda.script). */
    rc = arda_connect(&d, 0xC0A8A601, 7778, 0, 3000);
    CHECK(rc == ARDA_C_OK, "connected to a peer that never answers (%d)", rc);
    if (rc == ARDA_C_OK) {
        BYTE sig = AllocSignal(-1);
        struct DateStamp a, b;
        LONG ms;
        DateStamp(&a);
        rc = arda_command(&d, "PING", (arda_rx_init(&rx, buf, sizeof buf), &rx), 0, 800);
        DateStamp(&b);
        ms = ((b.ds_Minute - a.ds_Minute) * 60000) + (b.ds_Tick - a.ds_Tick) * 20;
        CHECK(rc == ARDA_C_TIMEOUT && ms < 12000, "no answer: the deadline ends the command (%d)", rc);
        SetSignal(1UL << sig, 1UL << sig);                  /* the cancel is already there */
        DateStamp(&a);
        arda_rx_init(&rx, buf, sizeof buf);
        rc = arda_command(&d, "PING", &rx, 1UL << sig, 30000);
        DateStamp(&b);
        ms = ((b.ds_Minute - a.ds_Minute) * 60000) + (b.ds_Tick - a.ds_Tick) * 20;
        CHECK(rc == ARDA_C_ABORTED && ms < 500, "cancelled by the caller's signal at once (%d, %ld ms)", rc, (long)ms);
        FreeSignal(sig);
    }
    arda_close(&d);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
