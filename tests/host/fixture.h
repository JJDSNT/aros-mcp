/* Server fixture shared by the host tests. */
#ifndef FIXTURE_H
#define FIXTURE_H
#include "../../src/core/mcp_http.h"
#include "../../src/core/mcp_schema.h"
#include <string.h>

static int fx_calls;

static int fx_echo(void *u, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    (void)u; (void)err;
    fx_calls++;
    mcp_w_obj(w);
    mcp_w_key(w, "args");
    mcp_w_raw(w, mcp_json_raw(a, n));
    mcp_w_obj_end(w);
    return 0;
}

static int fx_volumes(void *u, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    (void)u; (void)a; (void)n; (void)err;
    mcp_w_obj(w);
    mcp_w_key(w, "volumes");
    mcp_w_arr(w);
    mcp_w_latin1(w, "Caf\xe9", 4);
    mcp_w_cstr(w, "Work");
    mcp_w_arr_end(w);
    mcp_w_obj_end(w);
    return 0;
}

static int fx_fail(void *u, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    (void)u; (void)a; (void)n;
    mcp_w_obj(w);                       /* partial output must be discarded */
    *err = "device not mounted";
    return 1;
}

/* Tries to close the envelope and leaves junk. */
static int fx_bad(void *u, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    (void)u; (void)a; (void)n; (void)err;
    mcp_w_obj_end(w);
    mcp_w_cstr(w, "x");
    mcp_w_cstr(w, "y");
    return 0;
}

static int fx_huge(void *u, const mcp_doc *a, int n, mcp_writer *w, const char **err)
{
    int i;
    (void)u; (void)a; (void)n; (void)err;
    mcp_w_arr(w);
    for (i = 0; i < 100000 && !w->err; i++) mcp_w_int(w, i);
    mcp_w_arr_end(w);
    return 0;
}

static mcp_node fx_sn[5][64];
static mcp_tool fx_tools[5] = {
    { "echo", "Echo", "Echo arguments",
      "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"minimum\":-5,\"maximum\":10},"
      "\"s\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":3,\"enum\":[\"a\",\"\\u00e9\\u00e9\",\"abcd\"]},"
      "\"l\":{\"type\":\"array\",\"items\":{\"type\":\"boolean\"},\"minItems\":1,\"maxItems\":2},"
      "\"f\":{\"type\":\"number\"}},\"required\":[\"n\"],\"additionalProperties\":false}",
      fx_sn[0], 64, 1, fx_echo, NULL, { 0, 0, 0 } },
    { "list_volumes", NULL, "List volumes", "{\"type\":\"object\",\"additionalProperties\":false}",
      fx_sn[1], 64, 1, fx_volumes, NULL, { 0, 0, 0 } },
    { "fail", NULL, NULL, "{\"type\":\"object\"}", fx_sn[2], 64, 1, fx_fail, NULL, { 0, 0, 0 } },
    { "bad", NULL, NULL, "{\"type\":\"object\"}", fx_sn[3], 64, 1, fx_bad, NULL, { 0, 0, 0 } },
    { "huge", NULL, NULL, "{\"type\":\"object\"}", fx_sn[4], 64, 1, fx_huge, NULL, { 0, 0, 0 } },
};
static mcp_tool *fx_table[8];
static mcp_node fx_nodes[256];
static mcp_server fx = { "fixture", "0.0", "Test server.", fx_table, 8, 0, fx_nodes, 256 };

static const char *fx_init(int count)
{
    const char *e = NULL;
    int i;
    fx.tool_count = 0;
    for (i = 0; i < count && !e; i++) e = mcp_server_add_tool(&fx, &fx_tools[i]);
    return e;
}
#endif
