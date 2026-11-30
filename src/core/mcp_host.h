/* An endpoint's directory of provider sessions. Internal; no ABI. */
#ifndef MCP_HOST_H
#define MCP_HOST_H
#include "mcp_prov.h"

typedef struct {
    mcp_server *server;             /* for its static names */
    mcp_session **sessions;         /* caller's table; entries set before use, fixed */
    int count;
    mcp_dir dir;
} mcp_host;

void mcp_host_init(mcp_host *h, mcp_server *server, mcp_session **sessions, int count, mcp_pool *pool);
/* Sessions are known from here on, none open; pool may be initialised later. */
/* Checks tools and names, then opens an unused or idle session. NULL or a static reason. Owner task. */
const char *mcp_host_open(mcp_host *h, mcp_session *s);
/* The server forgets the directory. Before the loop's memory or the sessions go; 0 and
 * no change while a session is open or anything of one is in use. */
int mcp_host_done(mcp_host *h);
/* Worker: answer of r's call, which is consumed. Returns the HTTP status. */
int mcp_host_complete(mcp_server *s, mcp_req *r, mcp_span id, char *out, size_t cap, size_t *out_len);
/* Did anything change since asked? Takes the marks of all sessions. */
int mcp_host_changed(mcp_host *h);
#endif
