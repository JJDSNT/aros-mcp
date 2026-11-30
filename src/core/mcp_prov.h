/* Provider sessions with deferred answers (ADR 011, R1 to R5 and R7). Internal;
 * no ABI. A program whose tools are plain callbacks does not link this.
 *
 * The endpoint owns the session block and lends call slots to the provider. A
 * faulty provider exhausts its own block and nobody else's:
 *
 *   FREE -> RESERVED -> POSTED -> TAKEN -> ANSWERED -> FREE
 *                                   |  (client gone, timeout, provider gone)
 *                                   v
 *                               DETACHED  quarantine, FREE when really returned
 *
 * Four things, not to be confused:
 *   endpoint  owns the ledger, the blocks and the policy
 *   account   what the endpoint charges and reserves for; chosen by the endpoint
 *   session   one use of one block, from open to gone; named by its generation
 *   provider  the program behind a session; here only what it claims and does
 *
 * Budgets are kept by account and for the endpoint as a whole. Which account a session
 * belongs to is the endpoint's decision by whatever policy it has: nothing here asks who
 * a provider says it is, and there is no registry. Those that cannot be recognised share
 * an account, so another name or another session gains nothing. A reserve belongs to its
 * account only. A block stays charged, and what is in quarantine stays counted, while
 * anything of it is lent, whatever sessions came after.
 *
 * Health, and how it comes back:
 *   session   refuses new calls at max_quarantine detached calls or max_timeouts timeouts
 *             in a row; takes them again when everything detached has really returned
 *   account   no new session while max_quarantined bytes are out; possible again as they
 *             return. What never returns stays counted, because it is really gone: raising
 *             the limit, or declaring a provider ended, is an explicit act of the endpoint
 *   strikes   timeouts a session leaves behind add up to MCP_STRIKES_MAX in its account;
 *             each answer in time takes one off. They shorten the patience with the next
 *             session, always leaving one chance, and never refuse one
 * Endpoint-wide quarantine stops sessions beyond a reserve, not calls: a session that did
 * nothing wrong is served whatever the others did.
 *
 * This is accounting: it contains what a provider consumes through the contract.
 * Memory is shared; nothing here isolates (ADR 008). */
#ifndef MCP_PROV_H
#define MCP_PROV_H
#include "mcp_pool.h"

enum { MCP_K_FREE, MCP_K_RESERVED, MCP_K_POSTED, MCP_K_TAKEN, MCP_K_ANSWERED, MCP_K_DETACHED };
enum { MCP_P_UNUSED, MCP_P_OPEN, MCP_P_CLOSING, MCP_P_GONE };

typedef struct mcp_session mcp_session;

#define MCP_STRIKES_MAX 8

typedef struct {
    size_t max, reserved;           /* bytes of blocks: at most, and guaranteed */
    size_t max_quarantined;         /* no new session of this account above it */
    size_t used, quarantined;
    int strikes;                    /* see above */
} mcp_account;

typedef struct {
    size_t total, max_quarantined;  /* of the endpoint */
    size_t used, quarantined;
    mcp_account *accounts;
    int count;
} mcp_ledger;

typedef struct {
    mcp_session *s;
    mcp_req *req;                   /* while attached */
    uint8_t state, is_error;
    uint32_t serial;                /* of the taking; the answer names it */
    int next;
    const mcp_tool *tool;
    char *buf;                      /* arguments, then the answer: session block */
    size_t cap, len;
} mcp_pcall;

struct mcp_session {
    mcp_pool *pool;
    const char *name;
    uint8_t state, refusing, dirty;
    uint8_t charged;                /* the block counts in the ledger */
    uint8_t unproven;               /* declared gone, may still call in */
    uint32_t gen;                   /* of the session that uses the block */
    mcp_ledger *ledger;
    int account;
    size_t block;                   /* bytes charged for this block */
    int refs;                       /* listings and lookups under way */
    mcp_pcall *calls;
    int ncalls, head, tail;
    int lent, quarantined;          /* TAKEN or DETACHED; DETACHED */
    int timeouts;                   /* in a row */
    int max_quarantine, max_timeouts;
    mcp_tool *tools;
    int ntools;
    void (*wake)(void *ctx);        /* the provider; called without the lock */
    void *wake_ctx;
};

/* Endpoint. The block (s, calls, buffers, tools) stays the endpoint's. The fields
 * from name to wake_ctx, ledger, account and block are set before. NULL, or why not.
 * The provider gets s->gen and names it in every call: a former user of the block
 * is thereby told that its time is over. */
const char *mcp_prov_open(mcp_session *s, mcp_pool *pool);
int mcp_prov_ref(mcp_session *s);           /* 0: not open */
void mcp_prov_unref(mcp_session *s);
/* Worker, with r RUNNING. Copy the arguments between reserve and post. */
mcp_pcall *mcp_prov_reserve(mcp_session *s);            /* NULL: full, refusing, closed */
int mcp_prov_post(mcp_pcall *c, mcp_req *r);            /* 1: r is WAITING, hands off it */
void mcp_prov_unreserve(mcp_pcall *c);
void mcp_prov_consumed(mcp_pcall *c, mcp_req *r);       /* after reading the answer */
/* The provider session ended. ended: its task is proven gone and passed nothing
 * on, so what was lent comes back; otherwise it stays quarantined. */
void mcp_prov_gone(mcp_session *s, int ended);
int mcp_prov_idle(mcp_session *s);          /* the block may serve another session */
int mcp_prov_pinned(mcp_session *s);        /* it must not be freed, nor this code unloaded */
/* Changes the limits of an account, explicitly: the only way out of a permanent loss. */
void mcp_prov_limits(mcp_session *any, int account, size_t max, size_t reserved, size_t max_quarantined);
int mcp_prov_changed(mcp_session *s);       /* takes the change mark (R7) */

/* Provider, from its own task. */
mcp_pcall *mcp_prov_take(mcp_session *s, uint32_t gen);     /* NULL: nothing posted, or over */
int mcp_prov_over(mcp_session *s, uint32_t gen);            /* the session is closing or gone */
/* serial as it was when taken: anything else is not the answer that is due, and has no
 * effect. 0: nobody waited, or not due. */
int mcp_prov_answer(mcp_pcall *c, uint32_t serial, size_t len, int is_error);
/* 1: nothing is lent any more and the provider must not call again; else answer what
 * it holds and ask again. Also how a provider declared gone takes its leave. */
int mcp_prov_close(mcp_session *s, uint32_t gen);
void mcp_prov_signal(mcp_session *s, uint32_t gen);         /* something changed; coalesces */

#endif
