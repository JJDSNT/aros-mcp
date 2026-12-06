/* oca_bridge - the OpenCode bridge's tasks: one net task (the engine's WebSocket, oca_core, the
 * reconnects) and OCA_SLOTS workers, each running native calls through its own caller. Portable
 * on the plat layer; the caller is per platform (AROS: mcp.library; host: the linked client).
 *
 * Tasks and ownership. oca_bridge_run() runs in the net task, which owns the socket, the plat and
 * the core; nothing else touches them. A worker owns its caller and its answer buffer; the net
 * task reads that buffer only after the worker said done and before it hands the worker a new
 * job. The bridge's lock (the plat's) guards the job hand-over, the cancel flag and the caller's
 * armed state, so a cancel either finds the call not started (nothing is sent), or armed (the
 * caller's cancel: mcp.library's McpCallCancel for that turn), or ended (nothing to do).
 * Commands (cancel, drop, quit) come from any task once the bridge is up: they set a flag under
 * the lock and wake the net task, which acts on them. No task ever waits on the network for
 * another: the UI task only posts commands and receives events.
 *
 * Lifecycle. Before each connection the catalog is fetched again from the native endpoint
 * (tools/list, through a free worker) and frozen for that connection. A connection's end cancels
 * its running calls; their completions are recorded as undeliverable and dropped. Reconnects back
 * off from 0.5 s to 10 s, the delay reset once the engine finished initializing. Quit cancels what
 * runs, waits for the workers to end their runs (each bounded by its own timeout), then joins. */
#ifndef OCA_BRIDGE_H
#define OCA_BRIDGE_H
#include "oca_core.h"
#include "oca_ws.h"

typedef struct {
    uint32_t engine_ip;             /* host order */
    uint16_t engine_port;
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
} oca_cfg;

/* What a run gave. */
typedef struct {
    int outcome, kind, effect;
    size_t len;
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
    oca_core core;
    oca_ws ws;
    oca_worker wk[OCA_SLOTS];
    char auth[200], path[700], host[32];
    unsigned long connects;
} oca_bridge;

/* Runs until quit or max_connects; in the net task. 0 normal end, -1 could not start. */
int oca_bridge_run(oca_bridge *b, const oca_cfg *cfg);
/* From any task. 1 taken, 0 the bridge is not up. */
int oca_bridge_cancel(oca_bridge *b, int slot);
int oca_bridge_drop(oca_bridge *b);
int oca_bridge_quit(oca_bridge *b);
#endif
