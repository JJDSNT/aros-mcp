/* mcp_hub's caller on a POSIX host: the linked client (mcp_run_call, the same run mcp.library
 * wraps), with the library's effect decision. A run has a plat of its own, made by arm(): cancel is
 * plat_stop() on it, under the hub's lock; the run ends at its next wait, closing its socket, which
 * tells the server. TLS through the core's verified client when built with MCP_TLS. Benches only
 * (ASan, TSAN); on AROS the caller is src/app/mcp_hub_lib.c. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "mcp_hub.h"
#include "mcp_call.h"
#ifdef MCP_TLS
#include "mcp_tls.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST 65536
#define NODES 4096

struct mcp_hub_caller {
    plat p;
    mcp_peer peer;
    mcp_era era;
    long timeout;
    uint32_t ip;
    uint16_t port;
    size_t anscap;
    char req[MCP_HUB_ARGS_MAX + 2048], *ans, lst[LIST];
    mcp_node nodes[NODES], lnodes[NODES];
#ifdef MCP_TLS
    mcp_tls *tls;                   /* verified TLS; NULL plaintext */
    void *tmem;
    char tname[MCP_HUB_HOST];
#endif
};

mcp_hub_caller *mcp_hub_caller_new(void *owner, const mcp_hub_server *s, const char **why)
{
    (void)owner;
    mcp_hub_caller *c = calloc(1, sizeof *c);
    if (!c) { *why = "no memory"; return NULL; }
    c->anscap = s->answer + 4096;
    if (!(c->ans = malloc(c->anscap))) { free(c); *why = "no memory"; return NULL; }
    c->peer.name = "aros-mcp-hub";
    c->peer.version = "0.1";
    c->peer.host = s->host;          /* the hub's copies: alive while the server is */
    c->peer.path = s->path;
    c->peer.bearer = s->token;
    c->era.mode = s->era == MCP_HUB_ERA_MODERN ? MCP_ERA_MODERN : s->era == MCP_HUB_ERA_LEGACY ? MCP_ERA_LEGACY : MCP_ERA_UNKNOWN;
    c->timeout = s->timeout_ms;
    c->ip = s->ip;
    c->port = s->port;
#ifdef MCP_TLS
    if (s->tls_ca) {
        size_t size = mcp_tls_size(1, 0);
        const char *w;
        if (s->tls_name) strncpy(c->tname, s->tls_name, sizeof c->tname - 1);
        else snprintf(c->tname, sizeof c->tname, "%u.%u.%u.%u", (unsigned)(s->ip >> 24), (unsigned)(s->ip >> 16 & 255),
                      (unsigned)(s->ip >> 8 & 255), (unsigned)(s->ip & 255));
        if (!(c->tmem = malloc(size))) { *why = "no memory"; free(c->ans); free(c); return NULL; }
        if ((w = mcp_tls_client_init(c->tmem, size, 0, s->tls_ca, &c->tls)) != NULL) {
            *why = w; free(c->tmem); free(c->ans); free(c); return NULL;
        }
    }
#else
    if (s->tls_ca) { *why = "built without TLS"; free(c->ans); free(c); return NULL; }
#endif
    return c;
}

void mcp_hub_caller_free(mcp_hub_caller *c)
{
#ifdef MCP_TLS
    if (c->tls) mcp_tls_free(c->tls);
    free(c->tmem);
#endif
    free(c->ans);
    free(c);
}

int mcp_hub_caller_arm(mcp_hub_caller *c) { return plat_init(&c->p) ? 0 : -1; }
void mcp_hub_caller_cancel(mcp_hub_caller *c) { plat_stop(&c->p); }
void mcp_hub_caller_disarm(mcp_hub_caller *c) { plat_done(&c->p); }

/* As mcp.library's call_run decides. */
static int outcome(int rc)
{
    switch (rc) {
    case MCP_CALL_OK: return MCP_HUB_R_OK;
    case MCP_CALL_CONNECT: return MCP_HUB_R_CONNECT;
    case MCP_CALL_TIMEOUT: return MCP_HUB_R_TIMEOUT;
    case MCP_CALL_BREAK: return MCP_HUB_R_CANCELLED;
    case MCP_CALL_LIMIT: return MCP_HUB_R_LIMIT;
    case MCP_CALL_SEND: case MCP_CALL_CLOSED: return MCP_HUB_R_CLOSED;
    case MCP_CALL_TLS: return MCP_HUB_R_TLS;
    case MCP_CALL_REJECTED: return MCP_HUB_R_REJECTED;
    case MCP_CALL_BADARGS: return MCP_HUB_R_BADARGS;
    case MCP_CALL_STALE: return MCP_HUB_R_STALE;
    case MCP_CALL_ERA: return MCP_HUB_R_ERA;
    case MCP_CALL_AUTH: return MCP_HUB_R_AUTH;
    }
    return MCP_HUB_R_PROTOCOL;
}

void mcp_hub_caller_run(mcp_hub_caller *c, const char *method, const char *tool, const char *args, uint32_t deadline, mcp_hub_res *res)
{
    (void)deadline;
    mcp_run r;
    int rc;
    memset(&r, 0, sizeof r);
    memset(res, 0, sizeof *res);
    r.p = &c->p;
    r.ip = c->ip;
    r.port = c->port;
    r.peer = &c->peer;
    r.era = &c->era;
    r.timeout = c->timeout;
    r.req = c->req; r.reqcap = sizeof c->req;
    r.ans = c->ans; r.anscap = c->anscap; r.nodes = c->nodes; r.ncap = NODES;
    r.lst = c->lst; r.lstcap = sizeof c->lst; r.lnodes = c->lnodes; r.lncap = NODES;
#ifdef MCP_TLS
    if (c->tls) {
        if (mcp_tls_client_name(c->tls, c->tname)) { res->outcome = MCP_HUB_R_TLS; return; }
        r.tls = mcp_tls_transport(c->tls);
    }
#endif
    rc = mcp_run_call(&r, method, tool, args);
    if (rc == MCP_CALL_REJECTED || rc == MCP_CALL_BADARGS || rc == MCP_CALL_STALE || rc == MCP_CALL_ERA || rc == MCP_CALL_AUTH) {
        res->outcome = outcome(rc);
        res->effect = MCP_HUB_F_NONE;
    } else if (rc == MCP_CALL_OK && r.kind == MCP_C_INVALID) {
        res->outcome = MCP_HUB_R_PROTOCOL;
        res->effect = MCP_HUB_F_UNKNOWN;
    } else if (rc == MCP_CALL_OK) {
        mcp_span s = mcp_json_raw(&r.doc, r.node);
        res->outcome = MCP_HUB_R_OK;
        res->effect = MCP_HUB_F_DONE;
        res->kind = r.kind == MCP_C_RESULT ? MCP_HUB_K_RESULT : MCP_HUB_K_ERROR;
        res->text = s.p;            /* inside c->ans: valid until the next run */
        res->len = s.n;
    } else {
        res->outcome = outcome(rc);
        res->effect = !r.sent || rc == MCP_CALL_CONNECT || rc == MCP_CALL_TLS ? MCP_HUB_F_NONE : MCP_HUB_F_UNKNOWN;
    }
}
