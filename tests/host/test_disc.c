/* test_disc - the bounded directory of discovered endpoints (src/core/mcp_disc.c, ISSUE-0024 O6). */
#include "../../src/core/mcp_disc.h"
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int n_add, n_chg, n_rem, n_drop;
static char last[MCP_DISC_KEY];
static void ev(void *ctx, int kind, const mcp_disc_item *it)
{
    (void)ctx;
    if (kind == MCP_DISC_ADDED) n_add++;
    if (kind == MCP_DISC_CHANGED) n_chg++;
    if (kind == MCP_DISC_REMOVED) n_rem++;
    if (kind == MCP_DISC_DROPPED) n_drop++;
    snprintf(last, sizeof last, "%s", it->key);
}
static void reset(void) { n_add = n_chg = n_rem = n_drop = 0; last[0] = 0; }

static mcp_disc_item mk(const char *name, const char *host, unsigned ip, unsigned short port, const char *path)
{
    mcp_disc_item e;
    memset(&e, 0, sizeof e);
    snprintf(e.name, sizeof e.name, "%s", name);
    snprintf(e.host, sizeof e.host, "%s", host);
    snprintf(e.path, sizeof e.path, "%s", path);
    e.port = port;
    e.has_ipv4 = ip != 0;
    e.ipv4 = ip;
    return e;
}

int main(void)
{
    static mcp_disc_item mem[40];
    mcp_disc d;
    char k[MCP_DISC_KEY];
    mcp_disc_item a = mk("AROS one", "arosbox.local", 0xC0A8A602u, 8765, "/mcp"), b, e;
    int i;

    /* keys */
    CHECK(mcp_disc_key(&a, k) == 0 && !strcmp(k, "https://192.168.166.2:8765/mcp"));
    e = mk("x", "ArosBox.Local.", 0, 8765, "/mcp");
    CHECK(mcp_disc_key(&e, k) == 0 && !strcmp(k, "https://arosbox.local:8765/mcp"));   /* case, trailing dot */
    e = mk("x", "h", 0, 0, "/mcp");
    CHECK(mcp_disc_key(&e, k) == -1);                                                  /* no port */
    e = mk("x", "h", 0, 1, "mcp");
    CHECK(mcp_disc_key(&e, k) == -1);                                                  /* path not absolute */
    e = mk("x", "", 0, 1, "/mcp");
    CHECK(mcp_disc_key(&e, k) == -1);                                                  /* nowhere */
    e = mk("x", "evil@host/x", 0, 1, "/mcp");
    CHECK(mcp_disc_key(&e, k) == -1);                                                  /* no userinfo or path in a host */
    e = mk("x", "h", 0, 1, "/m cp");
    CHECK(mcp_disc_key(&e, k) == -1);

    /* added once, the same endpoint again is not new, a second name in the same run is no change */
    mcp_disc_init(&d, mem, 32, 2);
    reset();
    mcp_disc_begin(&d);
    CHECK(mcp_disc_seen(&d, &a, ev, NULL) == 0 && n_add == 1 && d.count == 1);
    b = mk("AROS one on eth1", "arosbox.local", 0xC0A8A602u, 8765, "/mcp");
    CHECK(mcp_disc_seen(&d, &b, ev, NULL) == 0 && n_add == 1 && n_chg == 0 && d.count == 1);
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(n_rem == 0);
    /* a later run with another name: changed; text sanitised */
    mcp_disc_begin(&d);
    b = mk("Renamed\x01", "arosbox.local", 0xC0A8A602u, 8765, "/mcp");
    CHECK(mcp_disc_seen(&d, &b, ev, NULL) == 0 && n_chg == 1 && !strcmp(d.items[0].name, "Renamed?"));
    mcp_disc_end(&d, 1, ev, NULL);
    /* missed once: kept; missed twice: removed */
    mcp_disc_begin(&d);
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 1 && n_rem == 0 && d.items[0].misses == 1);
    mcp_disc_begin(&d);
    mcp_disc_seen(&d, &a, ev, NULL);                  /* seen again: misses back to 0 */
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 1 && d.items[0].misses == 0);
    mcp_disc_begin(&d);
    mcp_disc_end(&d, 1, ev, NULL);
    mcp_disc_begin(&d);
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 0 && n_rem == 1 && !strcmp(last, "https://192.168.166.2:8765/mcp"));
    /* failed runs age nothing */
    reset();
    mcp_disc_begin(&d);
    mcp_disc_seen(&d, &a, ev, NULL);
    mcp_disc_end(&d, 1, ev, NULL);
    for (i = 0; i < 5; i++) { mcp_disc_begin(&d); mcp_disc_end(&d, 0, ev, NULL); }
    CHECK(d.count == 1 && n_rem == 0 && d.runs_failed == 5);
    /* withdrawn: removed at the end of that run */
    mcp_disc_begin(&d);
    e = a;
    e.removed = 1;
    CHECK(mcp_disc_seen(&d, &e, ev, NULL) == 0 && d.count == 1 && n_rem == 0);
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 0 && n_rem == 1);
    /* one name withdrawn while another name of the same endpoint is seen, either order: kept */
    reset();
    for (i = 0; i < 2; i++) {
        mcp_disc_begin(&d);
        mcp_disc_seen(&d, &a, ev, NULL);
        mcp_disc_end(&d, 1, ev, NULL);
        mcp_disc_begin(&d);
        b = mk("alias", "arosbox.local", 0xC0A8A602u, 8765, "/mcp");
        if (i) mcp_disc_seen(&d, &b, ev, NULL);
        mcp_disc_seen(&d, &e, ev, NULL);
        if (!i) mcp_disc_seen(&d, &b, ev, NULL);
        mcp_disc_end(&d, 1, ev, NULL);
        CHECK(d.count == 1 && n_rem == 0);
    }
    /* a withdrawal in a failed run removes nothing */
    mcp_disc_begin(&d);
    mcp_disc_seen(&d, &e, ev, NULL);
    mcp_disc_end(&d, 0, ev, NULL);
    CHECK(d.count == 1 && n_rem == 0);
    mcp_disc_begin(&d);
    mcp_disc_seen(&d, &e, ev, NULL);
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 0 && n_rem == 1);
    n_add = 1;
    /* withdrawn and unknown: nothing */
    mcp_disc_begin(&d);
    CHECK(mcp_disc_seen(&d, &e, ev, NULL) == 0 && n_rem == 1 && n_add == 1);
    mcp_disc_end(&d, 1, ev, NULL);
    /* unusable entries are ignored */
    e = mk("bad", "h", 0, 0, "/mcp");
    CHECK(mcp_disc_seen(&d, &e, ev, NULL) == -1 && d.count == 0);

    /* the bound: 32 kept, the rest dropped and counted, said once a run; removal in the middle keeps the rest */
    mcp_disc_init(&d, mem, 32, 2);
    reset();
    mcp_disc_begin(&d);
    for (i = 0; i < 35; i++) {
        e = mk("n", "h", 0x0A000001u + (unsigned)i, 8765, "/mcp");
        mcp_disc_seen(&d, &e, ev, NULL);
    }
    mcp_disc_end(&d, 1, ev, NULL);
    CHECK(d.count == 32 && n_add == 32 && d.dropped == 3 && n_drop == 1);
    mcp_disc_begin(&d);
    for (i = 0; i < 35; i++) {
        e = mk("n", "h", 0x0A000001u + (unsigned)i, 8765, "/mcp");
        e.removed = i == 10;
        mcp_disc_seen(&d, &e, ev, NULL);
    }
    mcp_disc_end(&d, 1, ev, NULL);
    /* the withdrawal frees its slot at the end of the run: the three are dropped again this run */
    CHECK(d.count == 31 && n_rem == 1 && d.dropped == 6 && n_drop == 2 && n_add == 32);
    mcp_disc_begin(&d);
    for (i = 0; i < 35; i++) {
        if (i == 10) continue;
        e = mk("n", "h", 0x0A000001u + (unsigned)i, 8765, "/mcp");
        mcp_disc_seen(&d, &e, ev, NULL);
    }
    mcp_disc_end(&d, 1, ev, NULL);
    /* the next run: the first of the dropped takes the slot, two dropped again */
    CHECK(d.count == 32 && n_add == 33 && d.dropped == 8 && n_drop == 3);
    {
        int dup = 0, j;
        for (i = 0; i < d.count; i++)
            for (j = i + 1; j < d.count; j++) dup |= !strcmp(d.items[i].key, d.items[j].key);
        CHECK(!dup);
    }
    /* overlong host: truncated field, so the key is refused rather than cut */
    {
        e = mk("long", "", 0, 1, "/mcp");
        memset(e.host, 'a', sizeof e.host - 1);
        e.host[sizeof e.host - 1] = 0;
        CHECK(mcp_disc_key(&e, k) == -1);
    }
    /* cap 0: nothing kept, nothing written */
    mcp_disc_init(&d, NULL, 0, 2);
    mcp_disc_begin(&d);
    CHECK(mcp_disc_seen(&d, &a, NULL, NULL) == 1 && d.dropped == 1);
    printf("test_disc: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
