/* The bridge's caller on AROS: one mcp.library call per worker, made in the worker's task and kept
 * across runs (so the era found, and a legacy session, stay with it).
 *
 * Cancellation is mcp.library's, for a named run: arm() takes the turn the next run will have
 * (McpCallTurn on an idle call), under the bridge's lock; a cancel for that turn, from the net
 * task, either ends the run before it sends anything (MCPF_NONE) or stops it while it runs, closing
 * the socket, which tells the native server (MCPF_UNKNOWN). The outcome is decided once, by the
 * library, whoever comes first. The answer is copied out before the call runs again. */
#define MCP_VIA_LIB
#include "oca_bridge.h"
#include "../../../src/lib/mcplib_priv.h"
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

extern struct Library *McpLibBase;

struct oca_caller {
    APTR call;
    uint64_t turn;
};

oca_caller *oca_caller_new(const oca_cfg *cfg, int index, const char **why)
{
    oca_caller *c = calloc(1, sizeof *c);
    ULONG era = cfg->era == 0 ? MCPC_ERA_AUTO : cfg->era == 1 ? MCPC_ERA_MODERN : MCPC_ERA_LEGACY;
    (void)index;
    if (!c) { *why = "no memory"; return NULL; }
    {
        struct TagItem t[] = {
            { MCPC_Address, cfg->native_ip }, { MCPC_Port, cfg->native_port },
            { MCPC_Path, (IPTR)(cfg->native_path ? cfg->native_path : "/mcp") },
            { MCPC_Name, (IPTR)"aros-mcp-bridge" }, { MCPC_Version, (IPTR)"0.1" },
            { MCPC_TimeoutMs, (IPTR)cfg->call_timeout_ms }, { MCPC_Era, era },
            { MCPC_Request, OCA_ARGS_MAX + 2048 }, { MCPC_Answer, OCA_ANSWER_MAX },
            { MCPC_Error, (IPTR)why },
            /* O5.1: TLS to the native endpoint, verified (mcptls.library, opened by the call) */
            { cfg->native_ca ? MCPC_TlsCA : TAG_IGNORE, (IPTR)cfg->native_ca },
            { cfg->native_ca && cfg->native_name ? MCPC_TlsName : TAG_IGNORE, (IPTR)cfg->native_name },
            { cfg->native_token ? MCPC_AuthToken : TAG_IGNORE, (IPTR)cfg->native_token },
            { TAG_DONE, 0 } };
        c->call = McpCallCreate(t);
    }
    if (!c->call) { free(c); return NULL; }
    return c;
}

void oca_caller_free(oca_caller *c)
{
    McpCallDispose(c->call);
    free(c);
}

int oca_caller_arm(oca_caller *c) { return McpCallTurn(c->call, &c->turn) ? 0 : -1; }
void oca_caller_cancel(oca_caller *c) { McpCallCancel(c->call, &c->turn); }
void oca_caller_disarm(oca_caller *c) { (void)c; }

void oca_caller_run(oca_caller *c, const char *method, const char *tool, const char *args, char *buf, size_t cap,
                    oca_result *r)
{
    LONG rc = McpCallRun(c->call, method, tool, args);
    const char *text = NULL;
    ULONG len = 0;
    IPTR kind = McpCallQuery(c->call, MCPQC_KIND);
    r->outcome = (int)rc;
    r->effect = (int)McpCallQuery(c->call, MCPQC_EFFECT);
    r->kind = OCA_K_NONE;
    r->len = 0;
    r->why = NULL;
    r->tls_flags = 0;
    if (rc == MCPR_TLS) {                       /* the library keeps the run's reason and verification flags */
        r->why = (const char *)McpCallQuery(c->call, MCPQC_TLS_WHY);
        r->tls_flags = (unsigned long)McpCallQuery(c->call, MCPQC_TLS_FLAGS);
    }
    if (rc == MCPR_OK && McpCallAnswer(c->call, &text, &len)) {
        if (len < cap) {
            memcpy(buf, text, len);
            buf[len] = 0;
            r->len = len;
            r->kind = kind == 1 ? OCA_K_RESULT : kind == 2 ? OCA_K_ERROR : OCA_K_NONE;
        } else {
            r->outcome = OCA_R_LIMIT;           /* answered, too big to hand over: the effect stays */
        }
    }
}
