/* mcp_hub's caller on AROS: one mcp.library call per server and run at once, made when the server is
 * added and kept across runs (the era found, a legacy session, its TLS and token stay with it).
 *
 * Cancellation is mcp.library's, for a named run: arm() takes the turn the next run will have
 * (McpCallTurn on an idle call), under the hub's lock; a cancel for that turn ends the run before
 * it sends anything (MCPF_NONE) or stops it while it runs, closing the socket (MCPF_UNKNOWN). The
 * outcome is decided once, by the library. The answer stays in the call's block until it runs
 * again or is disposed; the hub hands it over before either. The token and the CA are copied into
 * the call's block by the library (the token wiped when it is disposed). */
#define MCP_VIA_LIB
#include "../net/mcp_hub.h"
#include "../lib/mcplib_priv.h"
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

extern struct Library *McpLibBase;

struct mcp_hub_caller {
    APTR call;
    uint64_t turn;
};

mcp_hub_caller *mcp_hub_caller_new(void *owner, const mcp_hub_server *s, const char **why)
{
    (void)owner;
    mcp_hub_caller *c = calloc(1, sizeof *c);
    ULONG era = s->era == MCP_HUB_ERA_MODERN ? MCPC_ERA_MODERN : s->era == MCP_HUB_ERA_LEGACY ? MCPC_ERA_LEGACY : MCPC_ERA_AUTO;
    if (!c) { *why = "no memory"; return NULL; }
    {
        struct TagItem t[] = {
            { MCPC_Address, s->ip }, { MCPC_Port, s->port }, { MCPC_Path, (IPTR)s->path }, { MCPC_Host, (IPTR)s->host },
            { MCPC_Name, (IPTR)"aros-mcp-hub" }, { MCPC_Version, (IPTR)"0.1" },
            { MCPC_TimeoutMs, (IPTR)s->timeout_ms }, { MCPC_Era, era },
            { MCPC_Request, MCP_HUB_ARGS_MAX + 2048 }, { MCPC_Answer, (IPTR)s->answer },
            { MCPC_Error, (IPTR)why },
            { s->tls_ca ? MCPC_TlsCA : TAG_IGNORE, (IPTR)s->tls_ca },
            { s->tls_ca && s->tls_name ? MCPC_TlsName : TAG_IGNORE, (IPTR)s->tls_name },
            { s->token ? MCPC_AuthToken : TAG_IGNORE, (IPTR)s->token },
            { TAG_DONE, 0 } };
        c->call = McpCallCreate(t);
    }
    if (!c->call) { free(c); return NULL; }
    return c;
}

void mcp_hub_caller_free(mcp_hub_caller *c)
{
    McpCallDispose(c->call);
    free(c);
}

int mcp_hub_caller_arm(mcp_hub_caller *c) { return McpCallTurn(c->call, &c->turn) ? 0 : -1; }
void mcp_hub_caller_cancel(mcp_hub_caller *c) { McpCallCancel(c->call, &c->turn); }
void mcp_hub_caller_disarm(mcp_hub_caller *c) { (void)c; }

void mcp_hub_caller_run(mcp_hub_caller *c, const char *method, const char *tool, const char *args, uint32_t deadline, mcp_hub_res *r)
{
    (void)deadline;
    LONG rc = McpCallRun(c->call, method, tool, args);
    const char *text = NULL;
    ULONG len = 0;
    IPTR kind = McpCallQuery(c->call, MCPQC_KIND);
    memset(r, 0, sizeof *r);
    r->outcome = (int)rc;
    r->effect = (int)McpCallQuery(c->call, MCPQC_EFFECT);
    if (rc == MCPR_OK && McpCallAnswer(c->call, &text, &len)) {
        r->text = text;
        r->len = len;
        r->kind = kind == 1 ? MCP_HUB_K_RESULT : kind == 2 ? MCP_HUB_K_ERROR : MCP_HUB_K_NONE;
    }
}
