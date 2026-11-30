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
 * This is accounting. Memory is shared; nothing here isolates (ADR 008). */
#ifndef MCP_PROV_H
#define MCP_PROV_H
#include "mcp_pool.h"

enum { MCP_K_FREE, MCP_K_RESERVED, MCP_K_POSTED, MCP_K_TAKEN, MCP_K_ANSWERED, MCP_K_DETACHED };
enum { MCP_P_UNUSED, MCP_P_OPEN, MCP_P_CLOSING, MCP_P_GONE };

typedef struct mcp_session mcp_session;

typedef struct {
    mcp_session *s;
    mcp_req *req;                   /* while attached */
    uint8_t state, is_error;
    int next;
    const mcp_tool *tool;
    char *buf;                      /* arguments, then the answer: session block */
    size_t cap, len;
} mcp_pcall;

struct mcp_session {
    mcp_pool *pool;
    const char *name;
    uint8_t state, refusing, dirty;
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

/* Endpoint. The block (s, calls, buffers, tools) stays the endpoint's. */
void mcp_prov_open(mcp_session *s, mcp_pool *pool);     /* fields above already set */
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
int mcp_prov_idle(mcp_session *s);          /* the block may be reused or freed */
int mcp_prov_changed(mcp_session *s);       /* takes the change mark (R7) */

/* Provider, from its own task. */
mcp_pcall *mcp_prov_take(mcp_session *s);   /* NULL: nothing posted */
int mcp_prov_answer(mcp_pcall *c, size_t len, int is_error);    /* 0: nobody waited */
int mcp_prov_close(mcp_session *s);         /* 1: nothing is lent any more; else answer and ask again */
void mcp_prov_signal(mcp_session *s);       /* something changed; coalesces */

#endif
