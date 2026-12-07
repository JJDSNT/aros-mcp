/* test_srvlist - one list of MCP servers from several origins (src/core/mcp_srvlist.c, ISSUE-0024 O7). */
#include "../../src/core/mcp_srvlist.h"
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

enum { ENGINE, FOUND, ATTACHED };
static const char *const tags[] = { "engine", "discovered", "attached" };

static mcp_disc_item found(const char *name, const char *host, unsigned ip, unsigned short port)
{
    mcp_disc_item e;
    memset(&e, 0, sizeof e);
    snprintf(e.name, sizeof e.name, "%s", name);
    snprintf(e.host, sizeof e.host, "%s", host);
    snprintf(e.path, sizeof e.path, "/mcp");
    e.port = port;
    e.has_ipv4 = ip != 0;
    e.ipv4 = ip;
    mcp_disc_key(&e, e.key);
    return e;
}

static const mcp_sl_row *row_with(const mcp_srvlist *l, const char *key)
{
    int i;
    for (i = 0; i < l->count; i++)
        if (!strcmp(l->rows[i].key, key) || !strcmp(l->rows[i].key2, key)) return &l->rows[i];
    return NULL;
}

int main(void)
{
    static mcp_sl_row rows[8];
    mcp_srvlist l;
    char k[MCP_SL_URL], lab[400];
    const mcp_sl_row *r;
    mcp_disc_item a = found("AROS O7", "arosbox.local", 0xC0A8A602u, 8765), h = found("Host one", "palerma.local", 0xC0A8A601u, 9101);
    int i;

    /* normalisation */
    CHECK(mcp_url_norm("https://ArosBox.Local.:8765/mcp?x=1#f", k, sizeof k) == 0 && !strcmp(k, "https://arosbox.local:8765/mcp"));
    CHECK(mcp_url_norm("https://example.org", k, sizeof k) == 0 && !strcmp(k, "https://example.org:443/"));
    CHECK(mcp_url_norm("http://10.0.0.1/mcp", k, sizeof k) == 0 && !strcmp(k, "http://10.0.0.1:80/mcp"));
    CHECK(mcp_url_norm("https://[::1]:8443/mcp", k, sizeof k) == 0 && !strcmp(k, "https://[::1]:8443/mcp"));
    CHECK(mcp_url_norm("https://user:pw@host/mcp", k, sizeof k) == -1 && !k[0]);      /* never user info */
    CHECK(mcp_url_norm("ftp://host/mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm("https://host:0/mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm("https://host:70000/mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm("https://host:/mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm("https://ho st/mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm("https:///mcp", k, sizeof k) == -1);
    CHECK(mcp_url_norm(NULL, k, sizeof k) == -1);
    CHECK(mcp_url_norm("https://host/mcp", k, 10) == -1 && !k[0]);                  /* too long for out */

    mcp_srvlist_init(&l, rows, 8, tags, 3);
    /* the engine knows the AROS endpoint by name; discovery by address and the same name: one row */
    CHECK(mcp_srvlist_add(&l, ENGINE, "aros", "https://arosbox.local:8765/mcp", "connected") == 0);
    CHECK(mcp_srvlist_add_found(&l, FOUND, &a, "") == 0 && l.count == 1);
    r = row_with(&l, "https://192.168.166.2:8765/mcp");
    CHECK(r && r->origins == (1u << ENGINE | 1u << FOUND) && !strcmp(r->name[ENGINE], "aros") && !strcmp(r->name[FOUND], "AROS O7"));
    /* the engine by address works too, and a local server without a URL stands alone */
    CHECK(mcp_srvlist_add(&l, ENGINE, "byip", "https://192.168.166.1:9101/mcp", "failed") == 0);
    CHECK(mcp_srvlist_add_found(&l, FOUND, &h, "") == 0 && l.count == 2);
    CHECK(mcp_srvlist_add(&l, ENGINE, "fs", NULL, "connected") == 0 && l.count == 3);
    /* an attachment known only by name: its own row, even under a name another origin uses */
    CHECK(mcp_srvlist_add(&l, ATTACHED, "fs", NULL, "attached") == 0 && l.count == 4);
    /* refusals */
    CHECK(mcp_srvlist_add(&l, ENGINE, "bad", "https://u:p@h/mcp", "x") == -1);
    CHECK(mcp_srvlist_add(&l, 5, "bad", NULL, "x") == -1);
    CHECK(mcp_srvlist_add(&l, ENGINE, "", NULL, "x") == -1 && l.refused == 3);
    mcp_srvlist_finish(&l);
    /* clash flagged on both "fs" rows, not on the others; sorted by first name */
    for (i = 0; i < l.count; i++) {
        int fs = !strcmp(l.rows[i].name[ENGINE], "fs") || !strcmp(l.rows[i].name[ATTACHED], "fs");
        CHECK(!!(l.rows[i].flags & MCP_SL_CLASH) == fs);
    }
    CHECK(!strcmp(l.rows[0].name[ENGINE], "aros"));
    r = row_with(&l, "https://192.168.166.2:8765/mcp");
    mcp_srvlist_label(&l, r, lab, sizeof lab);
    CHECK(!strcmp(lab, "aros: engine connected, discovered as AROS O7 - https://arosbox.local:8765/mcp"));
    r = row_with(&l, "attached:fs");
    mcp_srvlist_label(&l, r, lab, sizeof lab);
    CHECK(!strcmp(lab, "fs: attached attached [name clash]"));
    /* a label cut short stays terminated */
    mcp_srvlist_label(&l, &l.rows[0], lab, 12);
    CHECK(strlen(lab) == 11);

    /* the two keys of one discovered endpoint matching two rows: merged into one */
    mcp_srvlist_clear(&l);
    mcp_srvlist_add(&l, ENGINE, "byname", "https://arosbox.local:8765/mcp", "connected");
    mcp_srvlist_add(&l, ATTACHED, "byaddr", "https://192.168.166.2:8765/mcp", "attached");
    mcp_srvlist_add(&l, ENGINE, "other", "https://other:1/mcp", "x");
    CHECK(l.count == 3);
    mcp_srvlist_add_found(&l, FOUND, &a, "");
    CHECK(l.count == 2);
    r = row_with(&l, "https://arosbox.local:8765/mcp");
    CHECK(r && r == row_with(&l, "https://192.168.166.2:8765/mcp") && r->origins == 7);
    CHECK(row_with(&l, "https://other:1/mcp") != NULL);

    /* bound: rows that do not fit are counted */
    mcp_srvlist_clear(&l);
    for (i = 0; i < 10; i++) {
        snprintf(k, sizeof k, "https://h%d/mcp", i);
        mcp_srvlist_add(&l, ENGINE, "n", k, "");
    }
    CHECK(l.count == 8 && l.dropped == 2);
    /* the same endpoint twice from one origin: under one name, one row; under two names (two
     * registrations, two credentials), two rows with their own states; another origin joins the first */
    mcp_srvlist_clear(&l);
    mcp_srvlist_add(&l, ENGINE, "first", "https://h/mcp", "a");
    mcp_srvlist_add(&l, ENGINE, "first", "https://H:443/mcp", "a");
    CHECK(l.count == 1 && !strcmp(l.rows[0].name[ENGINE], "first"));
    mcp_srvlist_add(&l, ENGINE, "second", "https://H:443/mcp", "b");
    CHECK(l.count == 2 && !strcmp(l.rows[1].name[ENGINE], "second") && !strcmp(l.rows[1].status[ENGINE], "b"));
    mcp_srvlist_add(&l, FOUND, "inst", "https://h/mcp", "");
    mcp_srvlist_finish(&l);
    {
        int fa = -1, b2 = -1;
        for (int q = 0; q < l.count; q++) {
            if (!strcmp(l.rows[q].name[ENGINE], "first")) fa = q;
            if (!strcmp(l.rows[q].name[ENGINE], "second")) b2 = q;
        }
        CHECK(l.count == 2 && fa >= 0 && b2 >= 0 && (l.rows[fa].origins & 1u << FOUND) && !(l.rows[b2].origins & 1u << FOUND));
    }
    /* no rows at all */
    mcp_srvlist_init(&l, NULL, 4, tags, 3);
    CHECK(mcp_srvlist_add(&l, ENGINE, "x", "https://h/mcp", "") == 1);
    printf("test_srvlist: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
