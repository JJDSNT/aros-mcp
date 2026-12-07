/* test_srvcfg - the servers a front end manages, persisted without secrets (src/core/mcp_srvcfg.c, ISSUE-0024 O8). */
#include "../../src/core/mcp_srvcfg.h"
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

int main(void)
{
    static mcp_sc_entry e[4];
    mcp_srvcfg c;
    char out[2048], name[MCP_SC_NAME], tok[MCP_SC_TOKEN], small[8];
    const char *tmp = "build/test_srvcfg.token";

    /* names */
    CHECK(mcp_sc_name_ok("aros-O8_1"));
    CHECK(!mcp_sc_name_ok("") && !mcp_sc_name_ok("a b") && !mcp_sc_name_ok("a/b") && !mcp_sc_name_ok(NULL));
    CHECK(!mcp_sc_name_ok("abcdefghijklmnopqrstuvwxyz0123456"));       /* 33: too long */
    mcp_sc_name_from("AROS O8 (test)", name, sizeof name);
    CHECK(!strcmp(name, "AROS-O8-test"));
    mcp_sc_name_from("  ..", name, sizeof name);
    CHECK(!strcmp(name, ""));
    mcp_sc_name_from("x\xc3\xa9y", name, sizeof name);
    CHECK(!strcmp(name, "x-y"));

    mcp_srvcfg_init(&c, e, 4);
    /* set: discovered must be https; by hand may be http (lab); no user info; bad paths */
    CHECK(mcp_srvcfg_set(&c, "aros", "https://192.168.166.2:8443/mcp", "C:ntoken", MCP_SC_FOUND) == 0);
    CHECK(mcp_srvcfg_set(&c, "lab", "http://192.168.166.2:8791/mcp", "C:nwrong", MCP_SC_MANUAL) == 0);
    CHECK(mcp_srvcfg_set(&c, "plainfound", "http://h/mcp", "", MCP_SC_FOUND) == -1);
    CHECK(mcp_srvcfg_set(&c, "ui", "https://u:p@h/mcp", "", MCP_SC_MANUAL) == -1);
    CHECK(mcp_srvcfg_set(&c, "tab", "https://h/mcp", "a\tb", MCP_SC_MANUAL) == -1);
    CHECK(mcp_srvcfg_set(&c, "bad name", "https://h/mcp", "", MCP_SC_MANUAL) == -1);
    CHECK(mcp_srvcfg_set(&c, "o", "https://h/mcp", "", 7) == -1 && c.refused == 5);
    /* replace by name, then the bound */
    CHECK(mcp_srvcfg_set(&c, "aros", "https://192.168.166.2:8443/mcp", "C:other", MCP_SC_FOUND) == 0 && c.count == 2);
    CHECK(!strcmp(mcp_srvcfg_find(&c, "aros")->tokenfile, "C:other"));
    CHECK(mcp_srvcfg_set(&c, "c", "https://c/mcp", "", MCP_SC_MANUAL) == 0);
    CHECK(mcp_srvcfg_set(&c, "d", "https://d/mcp", "", MCP_SC_MANUAL) == 0);
    CHECK(mcp_srvcfg_set(&c, "e", "https://e/mcp", "", MCP_SC_MANUAL) == 1 && c.count == 4);
    CHECK(mcp_srvcfg_remove(&c, "c") == 0 && c.count == 3 && !mcp_srvcfg_find(&c, "c") && mcp_srvcfg_find(&c, "d"));
    CHECK(mcp_srvcfg_remove(&c, "c") == -1);

    /* format and parse round trip; nothing but the four fields */
    CHECK(mcp_srvcfg_format(&c, out, sizeof out) > 0);
    CHECK(strstr(out, "mcp-servers 1\n") && strstr(out, "aros\thttps://192.168.166.2:8443/mcp\tC:other\tfound\n")
          && strstr(out, "lab\thttp://192.168.166.2:8791/mcp\tC:nwrong\tmanual\n"));
    CHECK(mcp_srvcfg_format(&c, small, sizeof small) == 0 && !small[0]);
    {
        static mcp_sc_entry e2[4];
        mcp_srvcfg c2;
        char again[2048];
        mcp_srvcfg_init(&c2, e2, 4);
        CHECK(mcp_srvcfg_parse(&c2, out, strlen(out)) == 3);
        CHECK(mcp_srvcfg_format(&c2, again, sizeof again) > 0 && !strcmp(again, out));
        /* bad lines refused, good ones kept; a name twice keeps the first; CRLF accepted */
        const char *t = "# x\r\nmcp-servers 1\r\nok\thttps://h/mcp\t\tmanual\r\nok\thttps://g/mcp\t\tmanual\n"
                        "short\thttps://h/mcp\n" "pf\thttp://h/mcp\t\tfound\n" "wh\thttps://h/mcp\t\telsewhere\n";
        CHECK(mcp_srvcfg_parse(&c2, t, strlen(t)) == 1 && !strcmp(c2.e[0].url, "https://h/mcp") && c2.refused == 4);
        CHECK(mcp_srvcfg_parse(&c2, "mcp-servers 3\n", 14) == -1 && c2.count == 0);
        CHECK(mcp_srvcfg_parse(&c2, "", 0) == -1);
        /* more lines than room: counted */
        const char *m = "mcp-servers 1\na\thttps://a/mcp\t\tmanual\nb\thttps://b/mcp\t\tmanual\nc\thttps://c/mcp\t\tmanual\n"
                        "d\thttps://d/mcp\t\tmanual\ne\thttps://e/mcp\t\tmanual\n";
        unsigned long r0 = c2.refused;
        CHECK(mcp_srvcfg_parse(&c2, m, strlen(m)) == 4 && c2.refused == r0 + 1);
    }

    /* O8(b): how an entry is reached; version 2 only when something is bridged; both read */
    {
        static mcp_sc_entry e3[4];
        mcp_srvcfg c3;
        char t3[1024];
        mcp_srvcfg_init(&c3, e3, 4);
        CHECK(mcp_srvcfg_set(&c3, "d", "https://d/mcp", "", MCP_SC_MANUAL) == 0 && c3.e[0].access == MCP_SC_DIRECT);
        CHECK(mcp_srvcfg_format(&c3, t3, sizeof t3) > 0 && strstr(t3, "mcp-servers 1\n") && strstr(t3, "d\thttps://d/mcp\t\tmanual\n"));
        CHECK(mcp_srvcfg_set_access(&c3, "arda", "http://127.0.0.1:8780/mcp", "", MCP_SC_MANUAL, MCP_SC_BRIDGE) == 0);
        CHECK(mcp_srvcfg_set_access(&c3, "x", "https://x/mcp", "", MCP_SC_FOUND, 7) == -1);
        CHECK(mcp_srvcfg_format(&c3, t3, sizeof t3) > 0 && strstr(t3, "mcp-servers 2\n") &&
              strstr(t3, "d\thttps://d/mcp\t\tmanual\tdirect\n") && strstr(t3, "arda\thttp://127.0.0.1:8780/mcp\t\tmanual\tbridge\n"));
        CHECK(mcp_srvcfg_parse(&c3, t3, strlen(t3)) == 2 && mcp_srvcfg_find(&c3, "arda")->access == MCP_SC_BRIDGE &&
              mcp_srvcfg_find(&c3, "d")->access == MCP_SC_DIRECT);
        CHECK(mcp_srvcfg_parse(&c3, "mcp-servers 2\na\thttps://a/mcp\t\tmanual\n", strlen("mcp-servers 2\na\thttps://a/mcp\t\tmanual\n")) == 0 && c3.refused > 0);   /* v2 needs 5 fields */
        CHECK(mcp_srvcfg_parse(&c3, "mcp-servers 1\na\thttps://a/mcp\t\tmanual\tbridge\n", strlen("mcp-servers 1\na\thttps://a/mcp\t\tmanual\tbridge\n")) == 0);         /* v1 has 4 */
        CHECK(mcp_srvcfg_parse(&c3, "mcp-servers 2\na\thttps://a/mcp\t\tfound\tsideways\n", strlen("mcp-servers 2\na\thttps://a/mcp\t\tfound\tsideways\n")) == 0);
    }

    /* tokens: trimmed; empty, control bytes, too long refused and cleared; no file */
    put(tmp, "  s3cret-token \n");
    CHECK(mcp_srvcfg_token(tmp, tok, sizeof tok) == 0 && !strcmp(tok, "s3cret-token"));
    put(tmp, "\n \n");
    CHECK(mcp_srvcfg_token(tmp, tok, sizeof tok) == -1 && !tok[0]);
    put(tmp, "ab\x01" "cd");
    CHECK(mcp_srvcfg_token(tmp, tok, sizeof tok) == -1 && !tok[0]);
    put(tmp, "a b");
    CHECK(mcp_srvcfg_token(tmp, tok, sizeof tok) == -1);
    put(tmp, "0123456789");
    CHECK(mcp_srvcfg_token(tmp, small, sizeof small) == -1 && !small[0]);
    CHECK(mcp_srvcfg_token("build/no-such-token", tok, sizeof tok) == -1);
    CHECK(mcp_srvcfg_token("", tok, sizeof tok) == -1);
    remove(tmp);

    printf("test_srvcfg: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
