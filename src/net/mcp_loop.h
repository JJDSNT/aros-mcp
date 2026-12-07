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

/* A protected transport over each connection's socket (ISSUE-0013), or none: plain TCP. The loop
 * knows nothing of how it is made. slot is the connection's index, 0 to conns - 1; every call is
 * made in the loop's own task (the owner of the sockets), never in a worker. */
enum { MCP_T_DONE, MCP_T_AGAIN, MCP_T_FAIL };
/* The bytes of one connection's socket, as the loop gives them: the transport needs nothing of
 * plat (a transport may live in another library). Results as plat_send and plat_recv. */
typedef struct {
    long (*send)(void *ctx, const char *b, size_t n);
    long (*recv)(void *ctx, char *b, size_t n);
    void *ctx;
} mcp_tio;
typedef struct {
    void *ctx;
    int (*open)(void *ctx, int slot, const mcp_tio *io);         /* 0, or -1: refused (memory) */
    int (*handshake)(void *ctx, int slot);                       /* MCP_T_* */
    long (*recv)(void *ctx, int slot, char *b, size_t n);        /* bytes, 0 closed, PLAT_AGAIN, PLAT_ERROR */
    long (*send)(void *ctx, int slot, const char *b, size_t n);  /* the same */
    int (*wants_write)(void *ctx, int slot);                     /* the last AGAIN: 1 to write, 0 to read, -1 none */
    /* Optional (NULL): after a handshake, what was agreed ("TLSv1.3", the suite's name). */
    void (*agreed)(void *ctx, int slot, const char **version, const char **suite);
    size_t (*pending)(void *ctx, int slot);                      /* bytes already read and decoded */
    void (*shutdown)(void *ctx, int slot);                       /* says the end (close_notify), best effort */
    void (*close)(void *ctx, int slot);                          /* frees the slot; the socket is the loop's */
    /* Optional: the loop's task begins and ends its use of the transport (the task its memory is
     * charged to). attach returns 0, or -1: the loop does not start. */
    int (*attach)(void *ctx);
    void (*detach)(void *ctx);
} mcp_transport;

typedef struct {
    uint32_t ip;                    /* host order; loopback unless asked */
    uint16_t port;
    mcp_http_config http;           /* max_body 0: the profile's */
    long read_ms, run_ms, write_ms;
    int rate, burst;                /* requests per second sustained, and burst; 0: none */
    const mcp_transport *tls;       /* NULL: plain */
    long handshake_ms;              /* with tls: time for the handshake, absolute from accept, never
                                       renewed by progress; 0: read_ms (ISSUE-0013) */
    int max_handshakes;             /* with tls: connections in their handshake at once; beyond,
                                       a new one is closed (n_handshake_refused); 0: conns / 2, at
                                       least 1. Bounds the CPU and memory handshakes take */
    int auth_plain;                 /* ADR 015: allow http.bearer without tls (a lab switch); without
                                       it a token over plaintext refuses to start */
} mcp_loop_config;

typedef struct {
    char *in, *out;
    char head[MCP_HTTP_HEAD_MAX];
    size_t in_len, head_len, out_len, rhead_len, sent;
    int status;
    uint32_t deadline;              /* as the connection's while it runs */
    mcp_span id;                    /* under the pool's lock; p NULL until known */
    int legacy;                     /* the request's era, told with it (ISSUE-0021) */
    int seen;                       /* MCP_SEEN_*: counted by the net task once answered */
    mcp_http_req q;
} mcp_job;

typedef struct {
    int fd, state, slot;
    void *loop;                     /* for the transport's view of the socket */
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
    unsigned long n_handshakes, n_handshake_failed, n_handshake_refused;
    unsigned long n_tls13, n_tls12;                 /* handshakes done, by version */
    /* Of n_done, by era (MCP_SEEN_*): no state kept per client, each request counted on its own
     * (the modern era is stateless). n_done = n_modern + n_legacy + n_version + the rest, which
     * failed before their era was known. Net task only, like the counters above. */
    unsigned long n_modern, n_legacy, n_version;
    unsigned long n_auth_refused;                   /* ADR 015: 401s, before any dispatch */
    const char *tls_version, *tls_suite;            /* of the last one (static strings) */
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
