/* Request lifecycle and bounded work queue (ADR 005). Portable: the platform
 * supplies one lock and a way to wake the workers and the owner.
 *
 * CREATED -> QUEUED -> RUNNING -> TERMINAL -> RECLAIMED (slot free again).
 * Exactly one terminal outcome is recorded; later attempts lose. Terminal does
 * not mean quiescent: the slot is reclaimed only when the owner and the worker
 * have both released it. */
#ifndef MCP_POOL_H
#define MCP_POOL_H
#include "mcp_server.h"

enum { MCP_R_FREE, MCP_R_CREATED, MCP_R_QUEUED, MCP_R_RUNNING, MCP_R_TERMINAL };
enum { MCP_O_NONE, MCP_O_DONE, MCP_O_CANCELLED, MCP_O_TIMEOUT, MCP_O_SHUTDOWN };

typedef struct mcp_pool mcp_pool;

typedef struct {
    mcp_pool *pool;
    uint8_t state, outcome, refs, cancel;
    int next;                       /* queue link */
    void *data;                     /* transport's, stable for the pool's life */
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
    int live;                       /* slots not FREE */
    int stopping;
};

void mcp_pool_init(mcp_pool *p, const mcp_pool_ops *ops, mcp_req *reqs, int count);

/* Owner side. */
mcp_req *mcp_pool_create(mcp_pool *p);          /* NULL: full or stopping */
int mcp_req_submit(mcp_req *r);                 /* 0: refused (stopping or terminal) */
int mcp_req_cancel(mcp_req *r, int outcome);    /* 1: this call decided the outcome */
int mcp_req_outcome(mcp_req *r);                /* MCP_O_NONE until terminal */
void mcp_req_release(mcp_req *r);               /* drops the caller's reference */

/* Worker side. take() gives RUNNING work with the worker's reference, or NULL
 * when the queue is empty; work cancelled while queued is dropped inside. */
mcp_req *mcp_pool_take(mcp_pool *p);
int mcp_req_cancelled(void *r);                 /* fits mcp_token.cancelled */
int mcp_req_finish(mcp_req *r);                 /* 1: DONE was recorded; then release */

/* Shutdown: refuses new work and ends everything pending with SHUTDOWN. The
 * pool's memory may go only once mcp_pool_idle() is true. */
void mcp_pool_stop(mcp_pool *p);
int mcp_pool_stopping(mcp_pool *p);
int mcp_pool_idle(mcp_pool *p);

#endif
