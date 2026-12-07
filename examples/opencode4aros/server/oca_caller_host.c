/* The bridge's caller on the host: the linked client (mcp_run_call, the same run mcp.library wraps),
 * with the library's effect decision. A run has a plat of its own, made by arm(): cancel is
 * plat_stop() on it, from the net task, under the bridge's lock; the run ends at its next wait,
 * closing its socket. Used by ocabridge for the ASan and TSAN benches; on AROS the caller is
 * oca_caller_lib.c, and nothing else in the bridge differs. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "oca_bridge.h"
#include "../../../src/net/mcp_call.h"
#include "../../../src/core/mcp_http.h"
#ifdef MCP_TLS
#include "../../../src/net/mcp_tls.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct oca_caller {
    plat p;
    mcp_peer peer;
    mcp_era era;
    long timeout;
    uint32_t ip;
    uint16_t port;
    char host[32], path[64];
    char req[16384], ans[OCA_ANSWER_MAX + 4096], lst[65536];
    mcp_node nodes[4096], lnodes[4096];
#ifdef MCP_TLS
    mcp_tls *tls;                   /* O5.1: the native endpoint over TLS, verified; NULL plain */
    void *tmem;
    char tname[256];
#endif
};

oca_caller *oca_caller_new(const oca_cfg *cfg, int index, const char **why)
{
    oca_caller *c = calloc(1, sizeof *c);
    (void)index;
    if (!c) { *why = "no memory"; return NULL; }
    if (cfg->native_token && !mcp_http_token_ok(cfg->native_token)) {    /* as McpCallCreate refuses it */
        *why = "invalid token: 16 to 256 characters of letters, digits, -._~+/ (and = at the end)";
        free(c);
        return NULL;
    }
    snprintf(c->host, sizeof c->host, "%u.%u.%u.%u:%u", (unsigned)(cfg->native_ip >> 24), (unsigned)(cfg->native_ip >> 16 & 255),
             (unsigned)(cfg->native_ip >> 8 & 255), (unsigned)(cfg->native_ip & 255), (unsigned)cfg->native_port);
    snprintf(c->path, sizeof c->path, "%s", cfg->native_path ? cfg->native_path : "/mcp");
    c->peer.name = "aros-mcp-bridge";
    c->peer.version = "0.1";
    c->peer.host = c->host;
    c->peer.path = c->path;
    if (cfg->native_token) c->peer.bearer = cfg->native_token;   /* the bridge's copy, alive while it runs */
    c->era.mode = cfg->era == 0 ? MCP_ERA_UNKNOWN : cfg->era == 1 ? MCP_ERA_MODERN : MCP_ERA_LEGACY;
    c->timeout = cfg->call_timeout_ms;
    c->ip = cfg->native_ip;
    c->port = cfg->native_port;
#ifdef MCP_TLS
    if (cfg->native_ca) {
        size_t size = mcp_tls_size(1, 0);
        const char *w;
        snprintf(c->tname, sizeof c->tname, "%s", cfg->native_name ? cfg->native_name : c->host);
        if (!cfg->native_name) *strchr(c->tname, ':') = 0;
        if (!(c->tmem = malloc(size))) { *why = "no memory"; free(c); return NULL; }
        if ((w = mcp_tls_client_init(c->tmem, size, 0, cfg->native_ca, &c->tls)) != NULL) { *why = w; free(c->tmem); free(c); return NULL; }
    }
#else
    if (cfg->native_ca) { *why = "built without TLS"; free(c); return NULL; }
#endif
    return c;
}

void oca_caller_free(oca_caller *c)
{
#ifdef MCP_TLS
    if (c->tls) mcp_tls_free(c->tls);
    free(c->tmem);
#endif
    free(c);
}
int oca_caller_arm(oca_caller *c) { return plat_init(&c->p) ? 0 : -1; }
void oca_caller_cancel(oca_caller *c) { plat_stop(&c->p); }
void oca_caller_disarm(oca_caller *c) { plat_done(&c->p); }

/* As mcp.library's call_run decides. */
static int outcome(int rc)
{
    switch (rc) {
    case MCP_CALL_OK: return OCA_R_OK;
    case MCP_CALL_CONNECT: return OCA_R_CONNECT;
    case MCP_CALL_TIMEOUT: return OCA_R_TIMEOUT;
    case MCP_CALL_BREAK: return OCA_R_CANCELLED;
    case MCP_CALL_LIMIT: return OCA_R_LIMIT;
    case MCP_CALL_SEND: case MCP_CALL_CLOSED: return OCA_R_CLOSED;
    case MCP_CALL_TLS: return OCA_R_TLS;
    case MCP_CALL_REJECTED: return OCA_R_REJECTED;
    case MCP_CALL_BADARGS: return OCA_R_BADARGS;
    case MCP_CALL_STALE: return OCA_R_STALE;
    case MCP_CALL_ERA: return OCA_R_ERA;
    case MCP_CALL_AUTH: return OCA_R_AUTH;
    }
    return OCA_R_PROTOCOL;
}

void oca_caller_run(oca_caller *c, const char *method, const char *tool, const char *args, char *buf, size_t cap,
                    oca_result *res)
{
    mcp_run r;
    int rc;
    memset(&r, 0, sizeof r);
    r.p = &c->p;
    r.ip = c->ip;
    r.port = c->port;
    r.peer = &c->peer;
    r.era = &c->era;
    r.timeout = c->timeout;
    r.req = c->req; r.reqcap = sizeof c->req;
    r.ans = c->ans; r.anscap = sizeof c->ans; r.nodes = c->nodes; r.ncap = 4096;
    r.lst = c->lst; r.lstcap = sizeof c->lst; r.lnodes = c->lnodes; r.lncap = 4096;
#ifdef MCP_TLS
    if (c->tls) {
        if (mcp_tls_client_name(c->tls, c->tname)) {
            res->outcome = OCA_R_TLS; res->effect = OCA_F_NONE; res->kind = OCA_K_NONE; res->len = 0;
            res->why = "TLS: the name to verify was refused"; res->tls_flags = 0;
            return;
        }
        r.tls = mcp_tls_transport(c->tls);
    }
#endif
    rc = mcp_run_call(&r, method, tool, args);
    res->len = 0;
    res->kind = OCA_K_NONE;
    res->why = NULL;
    res->tls_flags = 0;
#ifdef MCP_TLS
    if (rc == MCP_CALL_TLS && c->tls) {         /* as mcp.library: the reason and the verification flags */
        res->why = mcp_tls_client_why(c->tls);
        res->tls_flags = mcp_tls_client_flags(c->tls);
    }
#endif
    if (rc == MCP_CALL_REJECTED || rc == MCP_CALL_BADARGS || rc == MCP_CALL_STALE || rc == MCP_CALL_ERA || rc == MCP_CALL_AUTH) {
        res->outcome = outcome(rc); res->effect = OCA_F_NONE;
    } else if (rc == MCP_CALL_OK && r.kind == MCP_C_INVALID) {
        res->outcome = OCA_R_PROTOCOL; res->effect = OCA_F_UNKNOWN;
    } else if (rc == MCP_CALL_OK) {
        mcp_span s = mcp_json_raw(&r.doc, r.node);
        res->outcome = OCA_R_OK; res->effect = OCA_F_DONE;
        if (s.n < cap) {
            memcpy(buf, s.p, s.n);
            buf[s.n] = 0;
            res->len = s.n;
            res->kind = r.kind == MCP_C_RESULT ? OCA_K_RESULT : OCA_K_ERROR;
        } else { res->outcome = OCA_R_LIMIT; res->effect = OCA_F_UNKNOWN; }
    } else {
        res->outcome = outcome(rc);
        res->effect = !r.sent || rc == MCP_CALL_CONNECT || rc == MCP_CALL_TLS ? OCA_F_NONE : OCA_F_UNKNOWN;
    }
}

