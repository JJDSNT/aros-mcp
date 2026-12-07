/* oca_bridge - the OpenCode bridge's tasks: one net task (the link to the engine, oca_core, the
 * reconnects) and OCA_SLOTS workers, each running native calls through its own caller. One
 * implementation on the plat layer (Exec tasks and signals on AROS, pthreads on the host); only
 * the caller differs (AROS: mcp.library; host: the linked client, mcp_run_call).
 *
 * Tasks and ownership. oca_bridge_run() runs in the net task, which owns the link, the plat and
 * the core; nothing else touches them (the link's WebSocket runs on oc_ws's own task, which only
 * wakes the net task). A worker owns its caller and its answer buffer; the net
 * task reads that buffer only after the worker said done and before it hands the worker a new
 * job. The bridge's lock (the plat's) guards the job hand-over, the cancel flag and the caller's
 * armed state, so a cancel either finds the call not started (nothing is sent), or armed (the
 * caller's cancel: mcp.library's McpCallCancel for that turn), or ended (nothing to do).
 * Commands (cancel, drop, quit) come from any task once the bridge is up: they set a flag under
 * the lock and wake the net task, which acts on them. No task ever waits on the network for
 * another: the UI task only posts commands and receives events.
 *
 * Waits. The net task sleeps in plat_select until a wake: a worker's completion, a message or
 * state change of the link, a command, or a deadline it set (reconnect backoff, the catalog's
 * time limit). It never polls.
 *
 * Lifecycle. Before each connection the catalog is fetched again from the native endpoint
 * (tools/list, through a free worker) and frozen for that connection. A connection's end cancels
 * its running calls; their completions are recorded as undeliverable and dropped. Reconnects back
 * off from 0.5 s to 10 s, the delay reset once the engine finished initializing. Quit cancels what
 * runs, waits for the workers to end their runs (each bounded by its own timeout), then joins. */
#ifndef OCA_BRIDGE_H
#define OCA_BRIDGE_H
#include "oca_core.h"
#include "oca_link.h"
#include "../../../src/net/plat.h"

typedef struct {
    const char *engine;             /* the engine's base URL, http://host:port */
    const char *name;               /* the attachment's name: [a-zA-Z0-9_-]+ */
    const char *dir;                /* location[directory] on the engine's host, or NULL */
    const char *password;           /* the engine's server password, or NULL: none */
    uint32_t native_ip;
    uint16_t native_port;
    const char *native_path;        /* "/mcp" */
    int era;                        /* 0 auto, 1 modern, 2 legacy (default: legacy, as the engine) */
    long call_timeout_ms;           /* one native call, the whole run */
    const char *tools;              /* comma-separated selection: required, explicit */
    int max_connects;               /* 0: forever */
    void (*event)(void *ctx, const oca_event *e);
    void *event_ctx;
    /* O5.1. engine_ca: a PEM file of trusted authorities for a wss:// engine (curl's CAINFO);
     * NULL: curl's default. native_ca: PEM text; the native endpoint is then spoken to only over
     * TLS, its certificate and native_name (default: its address) verified; NULL: plain. */
    const char *engine_ca;
    const char *native_ca, *native_name;
    /* ADR 015. native_token: the native endpoint's Bearer token, sent on every native request, or
     * NULL. The engine's credential stays `password` (Basic), which may be a pairing session token
     * (oca_link_pair) instead of the server password. Neither is ever put in an event or a log. */
    const char *native_token;
    /* Benches only, NULL in production: called by a worker with no lock held, for a tools/call, at
     * the two points where a cancel can meet a call not yet running natively (OCA_GATE_*), so that a
     * bench can hold it there and cancel deterministically. */
    void (*test_gate)(void *ctx, int where, int slot);
} oca_cfg;
enum { OCA_GATE_HANDED, OCA_GATE_ARMED };   /* taken by its worker, not armed; armed, not run */

/* What a run gave. */
typedef struct {
    int outcome, kind, effect;
    size_t len;
    /* OCA_R_TLS: why (static, or NULL) and the certificate's verification flags (MBEDTLS_X509_BADCERT_*):
     * non-zero is a verification failure, which a retry cannot mend; zero is a handshake that failed
     * otherwise (the network, the peer), which may pass next time */
    const char *why;
    unsigned long tls_flags;
} oca_result;

/* The platform's caller, made in the worker's own task. arm, disarm and cancel run under the
 * bridge's lock; run without it. */
typedef struct oca_caller oca_caller;
oca_caller *oca_caller_new(const oca_cfg *cfg, int index, const char **why);
void oca_caller_free(oca_caller *c);
int oca_caller_arm(oca_caller *c);          /* 0: ready to run */
void oca_caller_cancel(oca_caller *c);      /* only while armed */
void oca_caller_disarm(oca_caller *c);
/* One native run; the answer (raw result or error object) copied into buf. */
void oca_caller_run(oca_caller *c, const char *method, const char *tool, const char *args, char *buf, size_t cap,
                    oca_result *r);

typedef struct {
    oca_caller *caller;
    const char *why;                /* why the caller could not be made (static), when dead */
    int has_job, running, armed, cancel, done, dead;
    const char *method, *tool, *args;
    oca_result res;
    char answer[OCA_ANSWER_MAX + 1];
} oca_worker;

typedef struct {
    oca_cfg cfg;
    plat net;
    int up, quit;                   /* atomic (oca_bridge.c) */
    int drop, cancel_req[OCA_SLOTS];
    int dropped;                    /* net task: this connection ends on request */
    oca_core core;
    oca_link link;
    oca_worker wk[OCA_SLOTS];
    unsigned long connects;
    int stop;                       /* why the bridge stopped by itself: OCA_STOP_*; 0 when asked to */
} oca_bridge;

/* A stop a retry cannot mend; programs report it in their exit code (mcpattach: RETURN_ERROR). */
enum { OCA_STOP_NONE, OCA_STOP_ENGINE_AUTH, OCA_STOP_ENGINE_LINK, OCA_STOP_NATIVE_AUTH, OCA_STOP_NATIVE_CALLER,
       OCA_STOP_NATIVE_CERT };

/* Runs until quit or max_connects; in the net task. 0 normal end, -1 could not start. */
int oca_bridge_run(oca_bridge *b, const oca_cfg *cfg);
/* From any task. 1 taken, 0 the bridge is not up. */
int oca_bridge_cancel(oca_bridge *b, int slot);
int oca_bridge_drop(oca_bridge *b);
int oca_bridge_quit(oca_bridge *b);
#endif
