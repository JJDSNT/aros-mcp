/* Streamable HTTP server loop: one owner task for all sockets, a few workers
 * for the tools. All memory is in mcp_loop, allocated once by the caller. */
#ifndef MCP_LOOP_H
#define MCP_LOOP_H
#include "plat.h"
#include "../core/mcp_http.h"

#define MCP_LOOP_CONNS 8
#define MCP_LOOP_HEAD 4096
#define MCP_LOOP_BODY 16384
#define MCP_LOOP_OUT 16384
#define MCP_LOOP_NODES 512

typedef struct {
    uint32_t ip;                    /* host order; loopback unless asked */
    uint16_t port;
    mcp_http_config http;
    int workers;
    long read_ms, run_ms, write_ms;
    int rate, burst;                /* requests per second sustained, and burst */
} mcp_loop_config;

typedef struct {
    char in[MCP_LOOP_HEAD + MCP_LOOP_BODY];
    char out[MCP_LOOP_OUT];
    char head[MCP_HTTP_HEAD_MAX];
    size_t in_len, head_len, out_len, rhead_len, sent;
    int status;
    mcp_span id;                    /* under the pool's lock; p NULL until known */
    mcp_http_req q;
} mcp_job;

typedef struct {
    int fd, state;
    mcp_req *req;
    uint32_t deadline;
} mcp_conn;

typedef struct {
    mcp_loop_config cfg;
    const mcp_server *server;       /* template; each worker has a copy */
    mcp_server wserver[PLAT_MAX_WORKERS];
    mcp_node wnodes[PLAT_MAX_WORKERS][MCP_LOOP_NODES];
    mcp_pool pool;
    mcp_req reqs[MCP_LOOP_CONNS];
    mcp_job jobs[MCP_LOOP_CONNS];
    mcp_conn conns[MCP_LOOP_CONNS];
    long tokens;                    /* rate limiter, thousandths */
    uint32_t tokens_at;
    unsigned long n_accepted, n_refused, n_done, n_cancelled, n_timeout, n_gone;
} mcp_loop;

/* Runs until a break. 0 on a clean end, -1 could not start, -2
 * references leaked. ready runs once the port is listening. */
int mcp_loop_run(mcp_loop *l, const mcp_loop_config *cfg, const mcp_server *s,
                 void (*ready)(void *), void *ready_arg);

#endif
