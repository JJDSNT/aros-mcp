/* OpenCode pilot O3: the bridge's protocol logic (oca_core) and WebSocket helpers, without I/O. */
#include "../../examples/opencode/oca_core.h"
#include "../../examples/opencode/oca_ws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char sent[8][OCA_OUT_MAX + 1];
static int nsent, submitted[16], nsub, cancelled[16], ncan, submit_fails;
static oca_event evs[64];
static int nev;
static char evtext[64][256];

static int o_send(void *c, const char *t, size_t n) { (void)c; if (nsent < 8) { memcpy(sent[nsent], t, n); sent[nsent][n] = 0; } nsent++; return 0; }
static int o_submit(void *c, int s) { (void)c; submitted[nsub++] = s; return submit_fails; }
static void o_cancel(void *c, int s) { (void)c; cancelled[ncan++] = s; }
static void o_event(void *c, const oca_event *e)
{
    (void)c;
    if (nev < 64) { evs[nev] = *e; snprintf(evtext[nev], sizeof evtext[nev], "%s", e->text ? e->text : ""); nev++; }
}
static uint32_t o_ms(void *c) { (void)c; return 1000; }

static void reset(void) { nsent = nsub = ncan = nev = submit_fails = 0; }

static void msg(oca_core *c, const char *s) { oca_message(c, s, strlen(s)); }

static const char LIST[] =
    "{\"tools\":[{\"name\":\"list_volumes\",\"description\":\"v\",\"inputSchema\":{\"type\":\"object\"},\"annotations\":{\"readOnlyHint\":true}},"
    "{\"name\":\"secret\",\"inputSchema\":{\"type\":\"object\"}},{\"name\":\"test_sleep\",\"inputSchema\":{\"type\":\"object\"}}]}";

static void t_ws_helpers(void)
{
    unsigned char d[20];
    char b[64], hex[41];
    int i;
    oca_sha1((const unsigned char *)"abc", 3, d);
    for (i = 0; i < 20; i++) sprintf(hex + 2 * i, "%02x", d[i]);
    CHECK(!strcmp(hex, "a9993e364706816aba3e25717850c26c9cd0d89d"), "sha1(abc) %s", hex);
    oca_sha1((const unsigned char *)"", 0, d);
    for (i = 0; i < 20; i++) sprintf(hex + 2 * i, "%02x", d[i]);
    CHECK(!strcmp(hex, "da39a3ee5e6b4b0d3255bfef95601890afd80709"), "sha1('') %s", hex);
    {
        const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";   /* 56 bytes: two blocks */
        oca_sha1((const unsigned char *)m, strlen(m), d);
        for (i = 0; i < 20; i++) sprintf(hex + 2 * i, "%02x", d[i]);
        CHECK(!strcmp(hex, "84983e441c3bd26ebaae4aa1f95129e5e54670f1"), "sha1(56) %s", hex);
    }
    {   /* RFC 6455 section 1.3 */
        const char *k = "dGhlIHNhbXBsZSBub25jZQ==258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        oca_sha1((const unsigned char *)k, strlen(k), d);
        oca_b64(d, 20, b);
        CHECK(!strcmp(b, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="), "accept %s", b);
    }
    oca_b64((const unsigned char *)"f", 1, b); CHECK(!strcmp(b, "Zg=="), "b64 f %s", b);
    oca_b64((const unsigned char *)"fo", 2, b); CHECK(!strcmp(b, "Zm8="), "b64 fo %s", b);
    oca_b64((const unsigned char *)"foo", 3, b); CHECK(!strcmp(b, "Zm9v"), "b64 foo %s", b);
    CHECK(oca_utf8_ok("caf\xc3\xa9", 5), "utf8 ok");
    CHECK(oca_utf8_ok("\xf0\x9f\x98\x80", 4), "utf8 4-byte");
    CHECK(!oca_utf8_ok("\xc3", 1), "utf8 truncated");
    CHECK(!oca_utf8_ok("\xc0\xaf", 2), "utf8 overlong");
    CHECK(!oca_utf8_ok("\xed\xa0\x80", 3), "utf8 surrogate");
    CHECK(!oca_utf8_ok("\xf4\x90\x80\x80", 4), "utf8 above U+10FFFF");
    CHECK(!oca_utf8_ok("\xff", 1), "utf8 0xff");
}

static void t_core(void)
{
    static oca_core c;
    oca_ops ops = { o_send, o_submit, o_cancel, o_event, o_ms, NULL };
    int k;
    reset();
    oca_init(&c, &ops, "aros-mcp-bridge", "0.1");
    k = oca_set_catalog(&c, LIST, strlen(LIST), "list_volumes,test_sleep,missing");
    CHECK(k == 2, "catalog kept %d", k);
    CHECK(strstr(c.catalog, "list_volumes") && strstr(c.catalog, "test_sleep") && !strstr(c.catalog, "secret"), "%s", c.catalog);
    CHECK(strstr(c.catalog, "\"readOnlyHint\":true") != NULL, "annotations kept raw");
    CHECK(nev >= 2 && strstr(evtext[0], "missing"), "missing selection noted: %s", evtext[0]);
    CHECK(oca_set_catalog(&c, "{\"x\":1}", 7, "a") == -1, "not a list");
    oca_set_catalog(&c, LIST, strlen(LIST), "list_volumes,test_sleep");
    oca_opened(&c);
    CHECK(c.gen == 1, "gen");

    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{}}}");
    CHECK(nsent == 1 && strstr(sent[0], "\"protocolVersion\":\"2025-06-18\"") && strstr(sent[0], "\"id\":0,"), "%s", sent[0]);
    CHECK(strstr(sent[0], "\"capabilities\":{\"tools\":{}}") != NULL, "no listChanged: %s", sent[0]);
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2099-01-01\"}}");
    CHECK(strstr(sent[0], "\"2025-11-25\"") != NULL, "unknown version -> 2025-11-25: %s", sent[0]);
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}");
    CHECK(c.initialized && nsent == 0, "initialized");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":\"p1\",\"method\":\"ping\"}");
    CHECK(nsent == 1 && !strcmp(sent[0], "{\"jsonrpc\":\"2.0\",\"id\":\"p1\",\"result\":{}}"), "%s", sent[0]);
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}");
    CHECK(strstr(sent[0], "\"result\":{\"tools\":[{\"name\":\"list_volumes\"") && !strstr(sent[0], "secret"), "%s", sent[0]);
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"resources/list\"}");
    CHECK(strstr(sent[0], "-32601") && strstr(sent[0], "resources/list"), "%s", sent[0]);
    reset();
    msg(&c, "not json");
    CHECK(nsent == 0 && c.malformed == 1, "malformed ignored");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"secret\",\"arguments\":{}}}");
    CHECK(nsent == 1 && strstr(sent[0], "-32602") && nsub == 0, "unselected tool refused: %s", sent[0]);

    /* A call answered with a result, raw. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"list_volumes\",\"arguments\":{\"a\":[1,2]},"
            "\"_meta\":{\"ai.opencode/sessionID\":\"ses_x\",\"progressToken\":5}}}");
    CHECK(nsub == 1 && submitted[0] == 0, "submitted slot 0");
    CHECK(!strcmp(c.slot[0].args, "{\"a\":[1,2]}") && !strcmp(c.slot[0].session, "ses_x") && !strcmp(c.slot[0].id, "5"), "slot args/session/id");
    { const char *a = "{\"content\":[{\"type\":\"text\",\"text\":\"RAM\"}]}"; oca_done(&c, 0, OCA_R_OK, OCA_K_RESULT, OCA_F_DONE, a, strlen(a)); }
    CHECK(nsent == 1 && !strcmp(sent[0], "{\"jsonrpc\":\"2.0\",\"id\":5,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"RAM\"}]}}"), "%s", sent[0]);
    CHECK(c.slot[0].state == OCA_FREE, "slot freed");

    /* The native server's JSON-RPC error, raw and distinct from isError. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"list_volumes\"}}");
    CHECK(!strcmp(c.slot[0].args, "{}"), "absent arguments -> {}");
    { const char *a = "{\"code\":-32602,\"message\":\"bad\"}"; oca_done(&c, 0, OCA_R_OK, OCA_K_ERROR, OCA_F_DONE, a, strlen(a)); }
    CHECK(!strcmp(sent[0], "{\"jsonrpc\":\"2.0\",\"id\":6,\"error\":{\"code\":-32602,\"message\":\"bad\"}}"), "%s", sent[0]);

    /* Not carried out, and an unknown effect: distinct codes, no retry. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"list_volumes\"}}");
    oca_done(&c, 0, OCA_R_CONNECT, OCA_K_NONE, OCA_F_NONE, NULL, 0);
    CHECK(strstr(sent[0], "-32001") && strstr(sent[0], "\"effect\":\"none\"") && strstr(sent[0], "\"outcome\":\"connect\""), "%s", sent[0]);
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"list_volumes\"}}");
    oca_done(&c, 0, OCA_R_TIMEOUT, OCA_K_NONE, OCA_F_UNKNOWN, NULL, 0);
    CHECK(strstr(sent[0], "-32002") && strstr(sent[0], "\"effect\":\"unknown\"") && strstr(sent[0], "not retried"), "%s", sent[0]);
    CHECK(nsub == 1, "no resubmission");
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":81,\"method\":\"tools/call\",\"params\":{\"name\":\"list_volumes\"}}");
    oca_done(&c, 0, OCA_R_LIMIT, OCA_K_NONE, OCA_F_DONE, NULL, 0);
    CHECK(strstr(sent[0], "-32004") && strstr(sent[0], "\"effect\":\"done\"") && !strstr(sent[0], "unknown"), "%s", sent[0]);

    /* The engine cancels: the native call is cancelled, no answer. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":99}}");
    CHECK(ncan == 0, "another id is not cancelled");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":9,\"reason\":\"x\"}}");
    CHECK(ncan == 1 && cancelled[0] == 0 && c.slot[0].engine_cancelled, "cancelled slot 0");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":9}}");
    CHECK(ncan == 1, "twice: once");
    oca_done(&c, 0, OCA_R_CANCELLED, OCA_K_NONE, OCA_F_UNKNOWN, NULL, 0);
    CHECK(nsent == 0 && c.cancelled == 1, "no answer for a cancelled request (%d sent)", nsent);

    /* A string id with a cancel by the same string. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":\"r-1\",\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":\"r-1\"}}");
    CHECK(ncan == 1, "string id cancelled");
    oca_done(&c, 0, OCA_R_CANCELLED, OCA_K_NONE, OCA_F_NONE, NULL, 0);
    CHECK(nsent == 0, "no answer");

    /* Busy: OCA_SLOTS running, the next is refused, effect none. */
    reset();
    for (k = 0; k < OCA_SLOTS + 1; k++) {
        char m[160];
        snprintf(m, sizeof m, "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}", 20 + k);
        msg(&c, m);
    }
    CHECK(nsub == OCA_SLOTS && nsent == 1 && strstr(sent[0], "-32003") && strstr(sent[0], "\"id\":24"), "busy: %d %s", nsub, sent[0]);

    /* The connection ends: running calls cancelled, completions dropped, never replayed. */
    reset();
    oca_closed(&c);
    CHECK(ncan == OCA_SLOTS, "all cancelled on close (%d)", ncan);
    oca_opened(&c);
    CHECK(c.gen == 2, "new generation");
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":30,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    CHECK(nsent == 1 && strstr(sent[0], "-32003"), "slots of the old connection still held: %s", sent[0]);
    reset();
    for (k = 0; k < OCA_SLOTS; k++) oca_done(&c, k, OCA_R_CANCELLED, OCA_K_NONE, OCA_F_UNKNOWN, NULL, 0);
    CHECK(nsent == 0 && c.undeliverable == OCA_SLOTS, "old completions dropped: %d sent", nsent);
    CHECK(nev >= 1 && evs[nev - 1].kind == OCA_EV_END && !evs[nev - 1].delivered && strstr(evtext[nev - 1], "undeliverable"), "recorded");
    /* The engine's cancel of an old id does not touch a new call with the same id. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    CHECK(nsub == 1 && c.slot[0].gen == 2, "new call in gen 2");
    oca_done(&c, 0, OCA_R_OK, OCA_K_RESULT, OCA_F_DONE, "{}", 2);
    CHECK(nsent == 1, "delivered in its own generation");

    /* A local cancel: the engine is answered, with the outcome. */
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":40,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    CHECK(oca_cancel_local(&c, 0) == 1 && ncan == 1, "local cancel");
    CHECK(oca_cancel_local(&c, 0) == 0, "local cancel once");
    oca_done(&c, 0, OCA_R_CANCELLED, OCA_K_NONE, OCA_F_UNKNOWN, NULL, 0);
    CHECK(nsent == 1 && strstr(sent[0], "-32002") && strstr(sent[0], "cancelled on AROS"), "%s", sent[0]);

    /* Submit failure: refused at once, slot free. */
    reset();
    submit_fails = 1;
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":41,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\"}}");
    CHECK(nsent == 1 && strstr(sent[0], "-32001") && c.slot[0].state == OCA_FREE, "%s", sent[0]);

    /* Limits. */
    reset();
    submit_fails = 0;
    {
        static char big[OCA_ARGS_MAX + 200];
        int n = snprintf(big, sizeof big, "{\"jsonrpc\":\"2.0\",\"id\":42,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\",\"arguments\":{\"x\":\"");
        memset(big + n, 'a', OCA_ARGS_MAX);
        strcpy(big + n + OCA_ARGS_MAX, "\"}}}");
        msg(&c, big);
        CHECK(nsent == 1 && strstr(sent[0], "too large") && nsub == 0, "args too large: %s", sent[0]);
    }
    reset();
    msg(&c, "{\"jsonrpc\":\"2.0\",\"id\":43,\"method\":\"tools/call\",\"params\":{\"name\":\"test_sleep\",\"arguments\":[1]}}");
    CHECK(nsent == 1 && strstr(sent[0], "must be an object"), "%s", sent[0]);
}

int main(void)
{
    t_ws_helpers();
    t_core();
    printf("test_oca: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
