/* mcp_hub - a program's consumption of several remote MCP servers at once (ISSUE-0024 O9).
 *
 * Generic: nothing of OpenCode or of any front end. A program (the OpenCode bridge, aros-agents,
 * any client) adds servers, each with its own address, TLS trust, token, era and limits; the hub
 * lists each one's tools, keeps its state, and runs calls to it on a pool of workers shared by all.
 * Internal prototype, not a public ABI: it may move into mcp.library once validated.
 *
 * Isolation. Each server has its own state, catalog, backoff, credentials and counters. A server
 * runs at most `callers` calls at once (its callers, 1 to MCP_HUB_CALLERS) and holds at most
 * MCP_HUB_PER_SERVER requests, queued or running; so a slow or hung server occupies at most its
 * callers' workers, each run bounded by its own timeout, and the others keep the rest. A refusal of
 * its credentials (HTTP 401) or of TLS stops that server only, not retried until it is enabled
 * again; an unreachable server backs off (0.5 s to 10 s) and lists again; the others are untouched.
 *
 * Resources. Everything is bounded: MCP_HUB_MAX servers (the program's own limit may be lower),
 * MCP_HUB_REQS requests in all, arguments of at most MCP_HUB_ARGS_MAX bytes, a catalog of at most
 * the server's answer size, a CA of at most MCP_HUB_CA_MAX. Memory is taken when a server is added
 * or a call made and given back when it is removed or the call ends; mcp_hub_bytes() says how
 * much the hub holds itself (a caller's own block, mcp.library's call, is the platform's).
 *
 * Credentials. A token is copied into the hub, sent only as "Authorization: Bearer" to its own
 * server, never put in an event, a note or a log, and wiped when the server is removed or the hub
 * stops. Without TLS a token is refused unless the server is marked as a lab (ADR 015).
 *
 * Tasks. One owner task calls every function here: the one that owns the plat and waits on it
 * (plat_select), calling mcp_hub_service() after each wake. The hub starts the plat's workers
 * (the plat has no other workers); they take queued requests, run them through the platform's
 * caller (AROS: mcp.library; host: the linked client) and wake the owner. Events are delivered in
 * the owner task, from mcp_hub_service() only; an event's strings live only during the event.
 *
 * Calls. mcp_hub_call() copies the arguments and queues the call; exactly one MCP_HUB_EV_DONE
 * follows, with the outcome and the effect kept apart (the numbers of mcp.library's MCPR_* and
 * MCPF_*): a cancel before the run is "cancelled, effect none"; during it, the caller's cancel
 * (the socket closed, effect unknown). Nothing is ever retried by the hub. The answer (the raw
 * result or error object) is valid only during the event. */
#ifndef MCP_HUB_H
#define MCP_HUB_H
#include "plat.h"
#include <stddef.h>
#include <stdint.h>

#define MCP_HUB_WORKER_STACK 65536  /* existing bounded worker reservation */
#define MCP_HUB_MAX 8               /* servers; the maintainer's bound (4 by default, up to 8) */
#define MCP_HUB_DEFAULT 4
#define MCP_HUB_REQS 16             /* requests, all servers */
#define MCP_HUB_PER_SERVER 4        /* one server's requests, queued or running */
#define MCP_HUB_CALLERS 2           /* one server's runs at once */
#define MCP_HUB_NAME 32
#define MCP_HUB_HOST 128
#define MCP_HUB_PATH 128
#define MCP_HUB_TOKEN 512
#define MCP_HUB_TOOL 64
#define MCP_HUB_ARGS_MAX 8192
#define MCP_HUB_CA_MAX 65536
#define MCP_HUB_ANSWER_DEFAULT 65536
#define MCP_HUB_ANSWER_MAX 262144

/* Outcomes as mcp.library's MCPR_*, effects as MCPF_*, kinds as MCPQC_KIND. */
enum { MCP_HUB_R_NONE, MCP_HUB_R_OK, MCP_HUB_R_CONNECT, MCP_HUB_R_TIMEOUT, MCP_HUB_R_CANCELLED, MCP_HUB_R_CLOSED,
       MCP_HUB_R_PROTOCOL, MCP_HUB_R_LIMIT, MCP_HUB_R_BADARGS, MCP_HUB_R_BUSY, MCP_HUB_R_NONET,
       MCP_HUB_R_REJECTED, MCP_HUB_R_NODNSSD, MCP_HUB_R_TLS, MCP_HUB_R_STALE, MCP_HUB_R_ERA, MCP_HUB_R_AUTH };
enum { MCP_HUB_F_NONE, MCP_HUB_F_UNKNOWN, MCP_HUB_F_DONE };
enum { MCP_HUB_K_NONE, MCP_HUB_K_RESULT, MCP_HUB_K_ERROR };
enum { MCP_HUB_ERA_AUTO, MCP_HUB_ERA_MODERN, MCP_HUB_ERA_LEGACY };

/* A server's states. STOPPED: refused (credentials, TLS, configuration) or disabled; nothing is
 * tried until mcp_hub_enable(). */
enum { MCP_HUB_S_FREE, MCP_HUB_S_LISTING, MCP_HUB_S_READY, MCP_HUB_S_BACKOFF, MCP_HUB_S_STOPPED,
       MCP_HUB_S_REMOVING };

/* Why a call was not queued. */
enum { MCP_HUB_Q_OK, MCP_HUB_Q_NOSERVER, MCP_HUB_Q_NOTREADY, MCP_HUB_Q_BUSY, MCP_HUB_Q_FULL,
       MCP_HUB_Q_BADARGS, MCP_HUB_Q_NOMEM };

typedef struct {
    const char *name;               /* [A-Za-z0-9_-], 1 to 31, unique in the hub */
    uint32_t ip;                    /* IPv4, host order */
    uint16_t port;
    const char *path;               /* NULL: "/mcp" */
    const char *host;               /* the Host header; NULL: "a.b.c.d:port" */
    const char *tls_ca;             /* PEM: TLS only, the certificate verified; NULL: plaintext */
    const char *tls_name;           /* the name verified; NULL: the host part of host, else the address */
    const char *token;              /* Bearer; NULL: none */
    int lab;                        /* a token without TLS is allowed: a lab only (ADR 015) */
    int era;                        /* MCP_HUB_ERA_* */
    long timeout_ms;                /* one run, all of it; 0: 30000 */
    int callers;                    /* runs at once, 1..MCP_HUB_CALLERS; 0: 1 */
    size_t answer;                  /* the largest answer taken; 0: MCP_HUB_ANSWER_DEFAULT */
} mcp_hub_server;

/* The platform's caller: one per server and run at once, made when the server is added, freed when
 * it is removed. arm, cancel and disarm run under the hub's lock; run without it, in a worker. */
typedef struct {
    int outcome, effect, kind;
    const char *text;               /* the answer, raw; valid until the next run or the free */
    size_t len;
} mcp_hub_res;
typedef struct mcp_hub_caller mcp_hub_caller;
mcp_hub_caller *mcp_hub_caller_new(void *owner, const mcp_hub_server *s, const char **why);
void mcp_hub_caller_free(mcp_hub_caller *c);
int mcp_hub_caller_arm(mcp_hub_caller *c);          /* 0: ready to run */
void mcp_hub_caller_cancel(mcp_hub_caller *c);      /* only while armed */
void mcp_hub_caller_disarm(mcp_hub_caller *c);
void mcp_hub_caller_run(mcp_hub_caller *c, const char *method, const char *tool, const char *args, uint32_t deadline, mcp_hub_res *r);

enum { MCP_HUB_EV_STATE, MCP_HUB_EV_CATALOG, MCP_HUB_EV_DONE, MCP_HUB_EV_REMOVED };
typedef struct {
    int kind;
    int server;                     /* its id */
    const char *name;
    int state;                      /* STATE: the new one */
    const char *text;               /* STATE: why, readable; never a credential */
    unsigned gen;                   /* CATALOG: the catalog's generation; DONE: the one it ran under */
    int ntools;                     /* CATALOG */
    int req;                        /* DONE */
    void *user;                     /* DONE: as given to mcp_hub_call */
    int outcome, effect, kind_of;   /* DONE: MCP_HUB_R_*, MCP_HUB_F_*, MCP_HUB_K_* */
    const char *answer;             /* DONE: raw, valid only during the event */
    size_t len;
    uint32_t ms;
} mcp_hub_event;

typedef struct mcp_hub mcp_hub;

/* The hub's size, to give mcp_hub_init a block of it (statically or from the program's heap). */
size_t mcp_hub_size(void);
/* Starts the workers (1..PLAT_MAX_WORKERS) on p, which the owner initialized and owns. max_servers:
 * the program's own bound, 1..MCP_HUB_MAX. NULL: started; else why not. */
const char *mcp_hub_init(void *mem, size_t size, plat *p, int max_servers, int workers,
                         void (*event)(void *ctx, const mcp_hub_event *e), void *ctx, mcp_hub **out);
/* Cancels everything, lets the runs end (each bounded), delivers their events, joins the workers,
 * gives back every block and wipes every token. The plat stays the owner's. */
void mcp_hub_stop(mcp_hub *h);

/* A server: copied (the strings may go once this returns), listed at once. Its id, or -1 (why). */
int mcp_hub_add(mcp_hub *h, const mcp_hub_server *s, const char **why);
/* Its calls cancelled; its events still delivered; MCP_HUB_EV_REMOVED once nothing of it runs. */
int mcp_hub_remove(mcp_hub *h, int id);
/* on: listed again now (backoff reset); off: its calls cancelled, STOPPED. 0, -1 unknown. */
int mcp_hub_enable(mcp_hub *h, int id, int on);
/* The catalog is listed again (a new generation once it answers). */
int mcp_hub_refresh(mcp_hub *h, int id);
int mcp_hub_find(const mcp_hub *h, const char *name);

/* A tools/call to a READY server. The request's id, or -1 with *why one of MCP_HUB_Q_*. */
int mcp_hub_call(mcp_hub *h, int id, const char *tool, const char *args, void *user, int *why);
/* 1: taken (its DONE follows), 0: no such request running or queued. */
int mcp_hub_cancel(mcp_hub *h, int req);

/* Completions, state changes and deadlines. The longest wait it allows, ms, or -1. */
long mcp_hub_service(mcp_hub *h);

typedef struct {
    int state;
    unsigned gen;                   /* the catalog's generation; 0: never listed */
    int ntools, running, queued;
    long backoff_ms;
    unsigned long calls, ok, failed, cancelled, refused, lists;
    char why[160];                  /* the last state's reason */
} mcp_hub_info;
int mcp_hub_info_of(const mcp_hub *h, int id, mcp_hub_info *out);       /* 0, -1 unknown */
/* The raw tools/list result of the current generation (valid until the next service or removal). */
int mcp_hub_catalog(const mcp_hub *h, int id, const char **text, size_t *len);
const char *mcp_hub_name(const mcp_hub *h, int id);
size_t mcp_hub_bytes(const mcp_hub *h);                  /* held by the hub itself, blocks included */
const char *mcp_hub_state_name(int state);
const char *mcp_hub_outcome_name(int outcome);
#endif
