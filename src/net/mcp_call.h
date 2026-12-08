/* One blocking client call on the plat layer. */
#ifndef MCP_CALL_H
#define MCP_CALL_H
#include "plat.h"
#include "../core/mcp_client.h"

#include "mcp_loop.h"

enum { MCP_CALL_OK, MCP_CALL_CONNECT, MCP_CALL_SEND, MCP_CALL_TIMEOUT, MCP_CALL_BREAK,
       MCP_CALL_CLOSED, MCP_CALL_PROTOCOL, MCP_CALL_LIMIT, MCP_CALL_TLS,
       MCP_CALL_REJECTED, MCP_CALL_BADARGS, MCP_CALL_STALE, MCP_CALL_ERA, MCP_CALL_AUTH };

/* Sends req, reads into rx (already initialised). Closing the socket is the
 * cancellation signal, so every early return also cancels on the server. */
int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms);
/* The same over a client transport (ISSUE-0013 T4: mcp_tls_client's), slot 0, or plain when tls
 * is NULL. timeout_ms bounds everything from the connect on: the handshake included, as one
 * absolute deadline. plat_stop (another task's cancel) ends it during the handshake as at any
 * other step, except while a step of the handshake computes. MCP_CALL_TLS: the handshake failed
 * (the transport says why: mcp_tls_client_why); nothing of the request was sent. */
int mcp_call_tls(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms,
                 const mcp_transport *tls);

/* ---- ISSUE-0021: one run of a client call, in either era ----
 * The era of a server is found once and kept in mcp_era across runs (the caller owns it, one per
 * call, so one per origin). Modes: MCP_ERA_UNKNOWN (auto: the default), MCP_ERA_MODERN,
 * MCP_ERA_LEGACY.
 *   auto, era unknown: a modern server/discover is the probe, and nothing else is ever sent to
 *     find the era (mcp_client_probe decides); legacy: initialize, notifications/initialized,
 *     the MCP-Session-Id kept if one was minted;
 *   modern: no probe, the requests as before ISSUE-0021;
 *   legacy: initialize while the era is unknown.
 * Nothing the caller asked for is ever sent twice by the run. A stale era ends the run with
 * MCP_CALL_STALE: a legacy session the server answers 404 to (the next run initializes again, no
 * probe); in auto, a 4xx that the other era's server would give (the era is forgotten, the next run
 * probes again): to a legacy request a modern error (-32022, -32020, -32021); to a modern one an
 * HTTP error without a JSON-RPC answer, -32022, or an implementation-defined server error (-32000
 * to -32099, how SDKs refuse a request without a session). Such a 4xx means the request was not
 * carried out: effect none. Only a tools/list or a server/discover, which change nothing, is sent again in the same
 * run, once, after that. One deadline from the run's start covers every exchange; plat_stop ends any. */
/* Observability (provisional, internal): why the era held is the one, and what made the call
 * forget one. mode is what was configured, era what is used; in auto, a legacy era is a fallback. */
enum { MCP_WHY_NONE,                /* no era yet, or the probe settled nothing */
       MCP_WHY_CONFIGURED,          /* mode modern or legacy: no probe */
       MCP_WHY_DISCOVERED,          /* auto: server/discover answered: modern */
       MCP_WHY_VERSION,             /* auto: -32022 naming only 2025-11-25: legacy */
       MCP_WHY_ERROR,               /* auto: another JSON-RPC error (e.g. -32601): legacy */
       MCP_WHY_HTTP };              /* auto: an HTTP 4xx without a JSON-RPC answer to the probe (an
                                       error with id null included): legacy */
enum { MCP_RESET_NONE,
       MCP_RESET_SESSION,           /* the legacy session was answered 404: initialize again */
       MCP_RESET_MODERN_REFUSAL,    /* auto: a legacy request refused as a modern server does */
       MCP_RESET_LEGACY_REFUSAL };  /* auto: a modern request refused as a legacy server does */

typedef struct {
    int mode, era;
    const char *version;            /* legacy: the version agreed (static) */
    char sid[MCP_SID_MAX + 1];      /* legacy: the session id, "" none */
    unsigned long probes, inits;    /* over the lifetime */
    int why;                        /* MCP_WHY_*: of the era held */
    int probe_status;               /* the last probe: HTTP status, and */
    long probe_code;                /*   its JSON-RPC error code, 0 none */
    unsigned long fallbacks;        /* auto decided legacy, over the lifetime */
    unsigned long resets;           /* an era or session forgotten as stale, over the lifetime */
    int reset_why;                  /* MCP_RESET_*: the last one */
    int reset_status;               /*   its HTTP status, and */
    long reset_code;                /*   its JSON-RPC error code, 0 none */
} mcp_era;

typedef struct {
    plat *p;
    uint32_t ip;
    uint16_t port;
    const mcp_transport *tls;       /* NULL: plain */
    mcp_peer *peer;                 /* its era fields are set by the run */
    mcp_era *era;
    long timeout;
    char *req, *ans, *lst;          /* lst NULL: no tools/list for a tools/call's schema */
    size_t reqcap, anscap, lstcap;
    mcp_node *nodes, *lnodes;
    int ncap, lncap;
    int (*permit_send)(void *arg);  /* optional, before the first requested write */
    void *permit_arg;
    /* out */
    mcp_doc doc;                    /* the answer, when MCP_CALL_OK: kind, node */
    int kind, node, status;
    int sent;                       /* the request asked for was (being) sent */
    uint32_t elapsed;
} mcp_run;

/* MCP_CALL_*: OK with kind and node; REJECTED (the tool's definition breaks the header rules),
 * BADARGS, STALE, ERA (the server's era could not be found or used: status says what it answered),
 * AUTH (ADR 015: an HTTP 401 at any step, the probe included; the era held is kept, nothing is
 * retried, and an endpoint that answers 401 carried nothing out). */
int mcp_run_call(mcp_run *r, const char *method, const char *tool, const char *args);
#endif
