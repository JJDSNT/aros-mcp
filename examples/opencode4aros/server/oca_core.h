/* oca_core - the OpenCode bridge's protocol logic, without I/O.
 *
 * The engine (OpenCode v2.4.5) is the MCP client inside a WebSocket the bridge opened; the bridge
 * is the MCP server for it and a client of a native aros-mcp endpoint, through the caller (in AROS
 * mcp.library). This module maps one to the other:
 *
 *   - initialize, ping and tools/list are answered here; the catalog is frozen per connection:
 *     the tools explicitly selected, as the native endpoint listed them, raw.
 *   - tools/call takes a slot (OCA_SLOTS, one per worker): bounded; when none is free the engine
 *     is told so, effect none. The raw JSON id is kept.
 *   - notifications/cancelled for a call of this connection cancels the native call; no answer
 *     is sent for it (MCP: the receiver does not answer a cancelled request).
 *   - a connection's end cancels its running calls; their completions are recorded as
 *     undeliverable and dropped. Nothing is ever sent again: no replay, on this connection or
 *     the next (a slot carries its connection's generation).
 *   - a completion is answered by its outcome and effect, kept distinct:
 *       an answer of the native server, result or error object  -> the same, raw
 *       not carried out (effect none)       -> JSON-RPC error -32001, data {effect:"none"}
 *       interrupted (effect unknown)        -> JSON-RPC error -32002, data {effect:"unknown"}
 *       busy, no slot                       -> JSON-RPC error -32003, effect none
 *       carried out, answer not usable      -> JSON-RPC error -32004, data {effect:"done"}
 *     The texts say plainly that an unknown effect may or may not have happened and that the
 *     call was not retried.
 * Session metadata (ai.opencode/sessionID) is kept for the record, never as authority.
 * Transport-free: messages in through oca_message, out through ops.send; the same core serves any
 * link to the engine. Single-threaded: only the net task calls in. */
#ifndef OCA_CORE_H
#define OCA_CORE_H
#include "../../../src/core/mcp_json.h"
#include <stddef.h>
#include <stdint.h>

#define OCA_SLOTS 4
#define OCA_ID_MAX 64
#define OCA_TOOL_MAX 64
#define OCA_ARGS_MAX 8192
#define OCA_SESSION_MAX 64
#define OCA_CATALOG_MAX 16384
#define OCA_NAMES_MAX 8
#define OCA_ANSWER_MAX 65536
#define OCA_OUT_MAX (OCA_ANSWER_MAX + 1024)

/* Outcomes: the same numbers as mcp.library's MCPR_*, effects as MCPF_*. */
enum { OCA_R_NONE, OCA_R_OK, OCA_R_CONNECT, OCA_R_TIMEOUT, OCA_R_CANCELLED, OCA_R_CLOSED, OCA_R_PROTOCOL,
       OCA_R_LIMIT, OCA_R_BADARGS, OCA_R_BUSY, OCA_R_NONET, OCA_R_REJECTED, OCA_R_NODNSSD, OCA_R_TLS,
       OCA_R_STALE, OCA_R_ERA, OCA_R_AUTH };
enum { OCA_F_NONE, OCA_F_UNKNOWN, OCA_F_DONE };
enum { OCA_K_NONE, OCA_K_RESULT, OCA_K_ERROR };

/* Slot states. */
enum { OCA_FREE, OCA_RUNNING };

typedef struct {
    int state;
    unsigned gen;                   /* the connection it came in on */
    int engine_cancelled;           /* notifications/cancelled: no answer */
    int local_cancelled;            /* cancelled here (the user, the connection's end) */
    char id[OCA_ID_MAX + 1];        /* the raw JSON id */
    char tool[OCA_TOOL_MAX + 1];
    char args[OCA_ARGS_MAX + 1];
    char session[OCA_SESSION_MAX + 1];
    uint32_t started;
} oca_slot;

/* OCA_EV_REFUSED: a call refused before anything was sent (id, reason, effect none, gen, occupied). */
enum { OCA_EV_STATE, OCA_EV_CATALOG, OCA_EV_CALL, OCA_EV_END, OCA_EV_NOTE, OCA_EV_REFUSED };

typedef struct {
    int kind;
    int slot;
    unsigned gen;
    int outcome, effect, delivered; /* OCA_EV_END; OCA_EV_REFUSED: outcome and effect (none) */
    int occupied;                   /* OCA_EV_REFUSED: slots running when it was refused */
    uint32_t ms;
    const char *tool, *id, *session, *text;
    const char *reason;             /* OCA_EV_REFUSED: "busy" */
} oca_event;

typedef struct {
    int (*send)(void *ctx, const char *text, size_t n);   /* one message to the engine; 0 sent */
    int (*submit)(void *ctx, int slot);                   /* start the native call of a slot; 0 ok */
    void (*cancel)(void *ctx, int slot);                  /* cancel it (any state) */
    void (*event)(void *ctx, const oca_event *e);
    uint32_t (*ms)(void *ctx);
    void *ctx;
} oca_ops;

typedef struct {
    oca_ops ops;
    const char *name, *version;     /* serverInfo */
    unsigned gen;
    int open, initialized;
    int free_mode;                  /* tests: 0 */
    int all_ok;                     /* O9 (oca_multi): the selection "*" keeps every listed tool; 0: only names */
    oca_slot slot[OCA_SLOTS];
    char catalog[OCA_CATALOG_MAX];  /* the tools array, raw: "[...]" */
    size_t catlen;
    int ntools;
    char names[OCA_NAMES_MAX][OCA_TOOL_MAX + 1];
    unsigned long calls, answered, cancelled, undeliverable, busy, malformed;
    mcp_node nodes[1024];
    char out[OCA_OUT_MAX];
} oca_core;

void oca_init(oca_core *c, const oca_ops *ops, const char *name, const char *version);
/* The catalog from a native tools/list result (raw) and the comma-separated selection. Returns
 * the tools kept, -1 when the answer is not a tools list. Selected names not listed are noted. */
int oca_set_catalog(oca_core *c, const char *result, size_t n, const char *selection);
void oca_opened(oca_core *c);       /* a new connection: a new generation */
void oca_closed(oca_core *c);       /* its end: running calls cancelled, answers dropped */
void oca_message(oca_core *c, const char *text, size_t n);
/* A native call ended. answer: the raw result or error object when kind is not OCA_K_NONE. */
void oca_done(oca_core *c, int slot, int outcome, int kind, int effect, const char *answer, size_t n);
/* A local cancel (the user): the engine is answered with the outcome when the call ends. */
int oca_cancel_local(oca_core *c, int slot);
const char *oca_outcome_name(int outcome);
#endif
