/* Request lifecycle and bounded work queue (ADR 005, ADR 011). Portable: the
 * platform supplies one lock and a way to wake the workers and the owner.
 *
 * CREATED -> QUEUED -> RUNNING -> TERMINAL -> reclaimed (slot free again).
 * A deferred request goes RUNNING -> WAITING -> QUEUED -> RUNNING once more; only
 * mcp_prov.c does that, and a program without it pays a few bytes per request.
 * Exactly one terminal outcome is recorded; later attempts lose. Terminal does
 * not mean quiescent: the slot is reclaimed only when every reference is back. */
#ifndef MCP_POOL_H
#define MCP_POOL_H
#include "mcp_server.h"

enum { MCP_R_FREE, MCP_R_CREATED, MCP_R_QUEUED, MCP_R_RUNNING, MCP_R_WAITING, MCP_R_TERMINAL };
enum { MCP_O_NONE, MCP_O_DONE, MCP_O_CANCELLED, MCP_O_TIMEOUT, MCP_O_SHUTDOWN, MCP_O_GONE };
/* What is known of the effects of a request that did not end in DONE. */
enum { MCP_E_NONE, MCP_E_UNKNOWN, MCP_E_DONE };

typedef struct mcp_pool mcp_pool;

typedef struct mcp_req {
    mcp_pool *pool;
    uint8_t state, outcome, refs, cancel, effect;
    int next;                       /* queue link */
    void *data;                     /* transport's, stable for the pool's life */
    void *call;                     /* provider call while deferred or answered */
} mcp_req;

typedef struct {
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void (*wake_workers)(void *ctx);    /* called without the lock */
    void (*wake_owner)(void *ctx);      /* called without the lock */
    void *ctx;
} mcp_pool_ops;

struct mcp_pool {
    mcp_pool_ops ops;
    mcp_req *reqs;
    int count, head, tail;
    int parked, parked_tail;        /* waiting for a turn, see mcp_req_park() */
    int sync, max_sync;             /* handlers of plain tools running, and how many may */
    int live;                       /* slots not FREE */
    int stopping;
    /* Locked: r, with a call and not running, just became terminal. NULL when
     * no provider module is in use. */
    void (*detach)(mcp_req *r);
    void *nudge;                    /* sessions whose provider must hear of it */
    void (*told)(mcp_pool *p);      /* and unlocked, after such: wakes them */
};

void mcp_pool_init(mcp_pool *p, const mcp_pool_ops *ops, mcp_req *reqs, int count);

/* Owner side. */
mcp_req *mcp_pool_create(mcp_pool *p);          /* NULL: full or stopping */
int mcp_req_submit(mcp_req *r);                 /* 0: refused (stopping or terminal) */
int mcp_req_cancel(mcp_req *r, int outcome);    /* 1: this call decided the outcome */
int mcp_req_outcome(mcp_req *r);                /* MCP_O_NONE until terminal */
int mcp_req_effect(mcp_req *r);                 /* meaningful once terminal */
void mcp_req_release(mcp_req *r);               /* drops the caller's reference */

/* Worker side. take() gives RUNNING work with the worker's reference, or NULL
 * when the queue is empty; work cancelled while queued is dropped inside. */
mcp_req *mcp_pool_take(mcp_pool *p);
int mcp_req_cancelled(void *r);                 /* fits mcp_token.cancelled */
int mcp_req_finish(mcp_req *r);                 /* 1: DONE was recorded; then release */

/* A plain tool runs on a worker. At most max_sync do at a time (0: no bound), so that
 * slow ones cannot take every worker from listings and deferred calls. enter() 0: no
 * turn now, the request was parked and the worker must leave it alone; it comes back
 * through take() when a turn is free. */
int mcp_req_enter(mcp_req *r);
void mcp_req_leave(mcp_pool *p);

/* Shutdown: refuses new work and ends everything pending with SHUTDOWN. The
 * pool's memory may go only once mcp_pool_idle() is true. */
void mcp_pool_stop(mcp_pool *p);
int mcp_pool_stopping(mcp_pool *p);
int mcp_pool_idle(mcp_pool *p);

/* For mcp_prov.c only, with the lock held. */
void mcp_pool_enqueue(mcp_req *r);              /* hands the reference to the queue */
void mcp_req_end(mcp_req *r, int outcome);
#endif
