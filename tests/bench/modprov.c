/* Model D, synchronous: a module LoadSeg() loads. Its first function gives the
 * tool table; nothing else is shared, no startup code, no libraries. */
#include "../../src/core/mcp_server.h"
static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e);
mcp_tool *mod_entry(int (**write_text)(mcp_writer *, const char *));
static mcp_node sn[16];
static int (*text)(mcp_writer *, const char *);
static mcp_tool tool = { "m_hello", 0, "Module", "{\"type\":\"object\"}", sn, 16, 1, 1, hello, 0, { 0, 0, 0 }, 0 };
__attribute__((section(".aros.startup"))) mcp_tool *mod_entry(int (**write_text)(mcp_writer *, const char *))
{
    text = *write_text;
    return &tool;
}
static int hello(void *u, const mcp_token *t, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)u; (void)t; (void)a; (void)n; (void)e;
    return text(w, "hello from the module");
}
