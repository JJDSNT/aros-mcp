/* Streamable HTTP server loop: one owner task for all sockets, a few workers for the
 * tools. All memory is one block the caller provides, as large as the configuration
 * asks; nothing is allocated later. No state outside it. */
#ifndef MCP_LOOP_H
#define MCP_LOOP_H
#include "plat.h"
#include "../core/mcp_http.h"

/* Bounds of one endpoint. Each is a stated limit with a stated answer when it is
 * reached: conns 503, head 431, body 413, nodes -32600, out an isError result, rate
 * 429. A smaller profile refuses sooner; it never answers less than the protocol asks. */
typedef struct {
    int conns;                      /* 1 and up */
    int workers;                    /* 1 to PLAT_MAX_WORKERS */
    int max_sync;                   /* plain tools at a time; 0: workers - 1, at least 1 */
    size_t head, body, out;         /* bytes per connection; out at least MCP_MIN_OUT */
    int nodes;                      /* JSON nodes of a request, per worker */
    unsigned long stack;            /* of a worker */
} mcp_profile;

extern const mcp_profile mcp_profile_default, mcp_profile_small;

typedef struct {
    uint32_t ip;                    /* host order; loopback unless asked */
    uint16_t port;
    mcp_http_config http;           /* max_body 0: the profile's */
    long read_ms, run_ms, write_ms;
    int rate, burst;                /* requests per second sustained, and burst; 0: none */
} mcp_loop_config;

typedef struct {
    char *in, *out;
    char head[MCP_HTTP_HEAD_MAX];
    size_t in_len, head_len, out_len, rhead_len, sent;
    int status;
    uint32_t deadline;              /* as the connection's while it runs */
    mcp_span id;                    /* under the pool's lock; p NULL until known */
    mcp_http_req q;
} mcp_job;

typedef struct {
    int fd, state;
    mcp_req *req;
    uint32_t deadline;
} mcp_conn;

typedef struct {
    plat *p;
    mcp_profile prof;
    mcp_loop_config cfg;
    const mcp_server *server;       /* template; each worker has a copy */
    mcp_server wserver[PLAT_MAX_WORKERS];
    mcp_pool pool;
    mcp_req *reqs;
    mcp_job *jobs;
    mcp_conn *conns;
    long tokens;                    /* rate limiter, thousandths */
    uint32_t tokens_at;
    unsigned long n_accepted, n_refused, n_done, n_cancelled, n_timeout, n_gone;
} mcp_loop;

/* Bytes of the block, or 0 for an invalid profile. */
size_t mcp_loop_size(const mcp_profile *prof);
/* Lays the loop out in mem, aligned as from an allocator. NULL or why not. After it
 * &l->pool may be given to a provider host; run starts using it. */
const char *mcp_loop_init(void *mem, size_t size, const mcp_profile *prof, const mcp_loop_config *cfg,
                          mcp_server *s, mcp_loop **l);
/* Runs until a break. 0 on a clean end, -1 could not start, -2 references leaked. ready
 * runs once the port is listening. */
int mcp_loop_run(mcp_loop *l, plat *p, void (*ready)(void *), void *ready_arg);

#endif
