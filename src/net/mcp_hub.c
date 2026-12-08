/* mcp_hub - see mcp_hub.h. */
#include "mcp_hub.h"
#include "../core/mcp_json.h"
#ifdef MCP_HUB_NATIVE
#include <exec/memory.h>
#include <proto/exec.h>
#define malloc(n) AllocVec((n), MEMF_ANY)
#define free(p) FreeVec(p)
#else
#include <stdlib.h>
#endif
#include <string.h>

enum { RQ_FREE, RQ_QUEUED, RQ_RUNNING, RQ_DONE };

typedef struct {
    int state, internal, server, caller, cancel;
    unsigned seq, gen;
    char tool[MCP_HUB_TOOL];
    char *args;
    size_t argsz;
    void *user;
    uint32_t started;
    mcp_hub_res res;
} hub_req;

typedef struct {
    int state;
    unsigned gen;
    char name[MCP_HUB_NAME], host[MCP_HUB_HOST], path[MCP_HUB_PATH], tname[MCP_HUB_HOST], token[MCP_HUB_TOKEN];
    char *ca;
    size_t casz;
    mcp_hub_server cfg;             /* its strings point into the fields above: stable */
    mcp_hub_caller *caller[MCP_HUB_CALLERS];
    int busy[MCP_HUB_CALLERS], ncallers;
    char *catalog;
    size_t catlen;
    int ntools;
    int listing;                    /* its tools/list request, -1 none */
    int reqs;                       /* its requests not yet delivered (the tools/list included) */
    long delay;
    uint32_t next;                  /* BACKOFF: when to list again */
    mcp_hub_info info;
} hub_srv;

struct mcp_hub {
    plat *p;
    int max, nworkers, quit, stopping;
    void (*event)(void *, const mcp_hub_event *);
    void *ctx;
    unsigned seq;
    size_t bytes;
    mcp_node *nodes;
    int ncap;
    hub_srv s[MCP_HUB_MAX];
    hub_req r[MCP_HUB_REQS];
};

#define LOCK(h) (h)->p->ops.lock((h)->p->ops.ctx)
#define UNLOCK(h) (h)->p->ops.unlock((h)->p->ops.ctx)
#define NODES 4096

/* Request states are written by the workers under the lock: read under it too. Only the owner
 * moves a request out of FREE or back into it. */
static int st_of(const mcp_hub *h, int k)
{
    int st;
    h->p->ops.lock(h->p->ops.ctx);
    st = h->r[k].state;
    h->p->ops.unlock(h->p->ops.ctx);
    return st;
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

size_t mcp_hub_size(void) { return sizeof(mcp_hub); }

const char *mcp_hub_state_name(int s)
{
    static const char *const n[] = { "free", "listing", "ready", "backing off", "stopped", "removing" };
    return s >= 0 && s <= MCP_HUB_S_REMOVING ? n[s] : "?";
}

const char *mcp_hub_outcome_name(int o)
{
    static const char *const n[] = { "none", "ok", "connect", "timeout", "cancelled", "closed", "protocol", "limit",
                                     "badargs", "busy", "nonet", "rejected", "nodnssd", "tls", "stale", "era", "auth" };
    return o >= 0 && o <= MCP_HUB_R_AUTH ? n[o] : "?";
}

/* ---- workers ---- */

/* Under the lock: the oldest queued request whose server has a free caller, armed and running; or a
 * request that could not be armed, ended (nonet). -1: nothing to do. */
static int pick(mcp_hub *h)
{
    int i, best = -1, c = -1;
    for (i = 0; i < MCP_HUB_REQS; i++) {
        hub_req *q = &h->r[i];
        hub_srv *s;
        int k;
        if (q->state != RQ_QUEUED) continue;
        s = &h->s[q->server];
        for (k = 0; k < s->ncallers && s->busy[k]; k++) ;
        if (k == s->ncallers) continue;
        if (best < 0 || (int)(q->seq - h->r[best].seq) < 0) { best = i; c = k; }
    }
    if (best >= 0) {
        hub_req *q = &h->r[best];
        hub_srv *s = &h->s[q->server];
        s->busy[c] = 1;
        q->caller = c;
        if (mcp_hub_caller_arm(s->caller[c])) {
            memset(&q->res, 0, sizeof q->res);
            q->res.outcome = MCP_HUB_R_NONET;
            q->state = RQ_DONE;
        } else
            q->state = RQ_RUNNING;
    }
    return best;
}

static void worker(void *arg, int i)
{
    mcp_hub *h = arg;
    (void)i;
    for (;;) {
        plat_worker_wait(h->p, i);
        for (;;) {
            int k;
            hub_req *q;
            mcp_hub_caller *c;
            mcp_hub_res res;
            LOCK(h);
            if (h->quit) { UNLOCK(h); return; }
            k = pick(h);
            if (k < 0) { UNLOCK(h); break; }
            q = &h->r[k];
            if (q->state == RQ_DONE) { UNLOCK(h); h->p->ops.wake_owner(h->p->ops.ctx); continue; }
            c = h->s[q->server].caller[q->caller];
            UNLOCK(h);
            memset(&res, 0, sizeof res);
            mcp_hub_caller_run(c, q->internal ? "tools/list" : "tools/call", q->internal ? NULL : q->tool,
                               q->internal ? NULL : q->args, q->started + (uint32_t)h->s[q->server].cfg.timeout_ms, &res);
            LOCK(h);
            mcp_hub_caller_disarm(c);
            q->res = res;                   /* res.text stays the caller's until the owner frees it */
            q->state = RQ_DONE;
            UNLOCK(h);
            h->p->ops.wake_owner(h->p->ops.ctx);
        }
    }
}

/* ---- the owner's side ---- */

static void emit(mcp_hub *h, mcp_hub_event *e)
{
    if (h->event) h->event(h->ctx, e);
}

static void copy(char *dst, size_t cap, const char *src);

static void set_state(mcp_hub *h, int id, int state, const char *why)
{
    hub_srv *s = &h->s[id];
    mcp_hub_event e;
    s->state = state;
    copy(s->info.why, sizeof s->info.why, why ? why : "");
    memset(&e, 0, sizeof e);
    e.kind = MCP_HUB_EV_STATE;
    e.server = id;
    e.name = s->name;
    e.state = state;
    e.text = s->info.why;
    e.gen = s->gen;
    emit(h, &e);
}

/* A bounded copy that tolerates overlap (a program may pass back a string of the hub's own). */
static void copy(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memmove(dst, src, n);
    dst[n] = 0;
}

static char *append(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    *out = 0;
    return out;
}

static char *decimal(char *out, unsigned number)
{
    char digits[3 * sizeof number];
    unsigned n = 0;
    do { digits[n++] = (char)('0' + number % 10); } while ((number /= 10));
    while (n) *out++ = digits[--n];
    *out = 0;
    return out;
}

/* The longest IPv4 form uses 21 bytes including the terminator. */
static void address(char *out, uint32_t ip, unsigned port)
{
    int shift;
    for (shift = 24; shift >= 0; shift -= 8) {
        out = decimal(out, (unsigned)(ip >> shift & 255));
        *out++ = shift ? '.' : ':';
    }
    decimal(out, port);
}

static int name_ok(const char *n)
{
    size_t i;
    if (!n || !*n) return 0;
    for (i = 0; n[i]; i++)
        if (i >= MCP_HUB_NAME - 1 || !((n[i] >= 'a' && n[i] <= 'z') || (n[i] >= 'A' && n[i] <= 'Z') ||
                                        (n[i] >= '0' && n[i] <= '9') || n[i] == '_' || n[i] == '-'))
            return 0;
    return 1;
}

const char *mcp_hub_init(void *mem, size_t size, plat *p, int max_servers, int workers,
                         void (*event)(void *ctx, const mcp_hub_event *e), void *ctx, mcp_hub **out)
{
    mcp_hub *h = mem;
    int i;
    *out = NULL;
    if (!mem || size < sizeof *h || !p) return "no block";
    if (max_servers < 1 || max_servers > MCP_HUB_MAX) return "servers: 1 to 8";
    if (workers < 1 || workers > PLAT_MAX_WORKERS) return "workers: 1 to PLAT_MAX_WORKERS";
    memset(h, 0, sizeof *h);
    h->p = p;
    h->max = max_servers;
    h->nworkers = workers;
    h->event = event;
    h->ctx = ctx;
    h->bytes = sizeof *h;
    for (i = 0; i < MCP_HUB_MAX; i++) h->s[i].listing = -1;
    if (!plat_workers_start(p, workers, MCP_HUB_WORKER_STACK, worker, h)) {
        LOCK(h);
        h->quit = 1;
        UNLOCK(h);
        p->ops.wake_workers(p->ops.ctx);
        plat_workers_join(p);
        return "the workers did not start";
    }
    *out = h;
    return NULL;
}

int mcp_hub_find(const mcp_hub *h, const char *name)
{
    int i;
    for (i = 0; name && i < MCP_HUB_MAX; i++)
        if (h->s[i].state != MCP_HUB_S_FREE && !strcmp(h->s[i].name, name)) return i;
    return -1;
}

const char *mcp_hub_name(const mcp_hub *h, int id)
{
    return id >= 0 && id < MCP_HUB_MAX && h->s[id].state != MCP_HUB_S_FREE ? h->s[id].name : NULL;
}

static void free_server(mcp_hub *h, hub_srv *s)
{
    int k;
    for (k = 0; k < s->ncallers; k++)
        if (s->caller[k]) mcp_hub_caller_free(s->caller[k]);
    if (s->ca) { wipe(s->ca, s->casz); free(s->ca); h->bytes -= s->casz; }
    if (s->catalog) { free(s->catalog); h->bytes -= s->catlen + 1; }
    wipe(s->token, sizeof s->token);
    LOCK(h);
    memset(s, 0, sizeof *s);
    s->listing = -1;
    UNLOCK(h);
}

int mcp_hub_add(mcp_hub *h, const mcp_hub_server *in, const char **why)
{
    int i, id = -1, used = 0, k;
    hub_srv *s;
    const char *w = NULL;
    *why = NULL;
    if (h->stopping) { *why = "the hub is stopping"; return -1; }
    if (!in || !name_ok(in->name)) { *why = "name: 1 to 31 of A-Z a-z 0-9 _ -"; return -1; }
    if (mcp_hub_find(h, in->name) >= 0) { *why = "a server of that name is already there"; return -1; }
    for (i = 0; i < MCP_HUB_MAX; i++) {
        if (h->s[i].state != MCP_HUB_S_FREE) used++;
        else if (id < 0) id = i;
    }
    if (used >= h->max || id < 0) { *why = "no room for another server (the hub's bound)"; return -1; }
    if (!in->port) { *why = "no port"; return -1; }
    if (in->token && *in->token && !in->tls_ca && !in->lab) { *why = "a token without TLS only in a lab"; return -1; }
    if (in->token && strlen(in->token) >= MCP_HUB_TOKEN) { *why = "token too long"; return -1; }
    if ((in->path && strlen(in->path) >= MCP_HUB_PATH) || (in->host && strlen(in->host) >= MCP_HUB_HOST) ||
        (in->tls_name && strlen(in->tls_name) >= MCP_HUB_HOST)) { *why = "path, host or TLS name too long"; return -1; }
    if (in->tls_ca && strlen(in->tls_ca) >= MCP_HUB_CA_MAX) { *why = "CA too long"; return -1; }
    if (in->callers < 0 || in->callers > MCP_HUB_CALLERS) { *why = "callers: 1 or 2"; return -1; }
    if (in->answer > MCP_HUB_ANSWER_MAX) { *why = "answer bound too large"; return -1; }
    if (in->era < MCP_HUB_ERA_AUTO || in->era > MCP_HUB_ERA_LEGACY) { *why = "era"; return -1; }
    s = &h->s[id];
    memset(s, 0, sizeof *s);
    s->listing = -1;
    copy(s->name, sizeof s->name, in->name);
    copy(s->path, sizeof s->path, in->path ? in->path : "/mcp");
    if (in->host) copy(s->host, sizeof s->host, in->host);
    else address(s->host, in->ip, in->port);
    if (in->tls_name) copy(s->tname, sizeof s->tname, in->tls_name);
    else {
        char *colon;
        copy(s->tname, sizeof s->tname, s->host);
        if (s->tname[0] == '[') s->tname[0] = 0;        /* no IPv6 literal here: the address below */
        else if ((colon = strchr(s->tname, ':')) != NULL) *colon = 0;
    }
    if (in->token) copy(s->token, sizeof s->token, in->token);
    if (in->tls_ca) {
        s->casz = strlen(in->tls_ca) + 1;
        if (!(s->ca = malloc(s->casz))) { *why = "no memory"; s->casz = 0; return -1; }
        memcpy(s->ca, in->tls_ca, s->casz);
        h->bytes += s->casz;
    }
    s->cfg = *in;
    s->cfg.name = s->name;
    s->cfg.path = s->path;
    s->cfg.host = s->host;
    s->cfg.tls_name = s->tname[0] ? s->tname : NULL;
    s->cfg.tls_ca = s->ca;
    s->cfg.token = s->token[0] ? s->token : NULL;
    if (!s->cfg.timeout_ms) s->cfg.timeout_ms = 30000;
    if (!s->cfg.callers) s->cfg.callers = 1;
    if (!s->cfg.answer) s->cfg.answer = MCP_HUB_ANSWER_DEFAULT;
    for (k = 0; k < s->cfg.callers; k++) {
        if (!(s->caller[k] = mcp_hub_caller_new(h->ctx, &s->cfg, &w))) {
            s->ncallers = k;
            free_server(h, s);
            *why = w ? w : "the caller could not be made";
            return -1;
        }
        s->ncallers = k + 1;
    }
    s->delay = 500;
    set_state(h, id, MCP_HUB_S_LISTING, "listing its tools");
    h->p->ops.wake_owner(h->p->ops.ctx);
    return id;
}

/* Under no lock, in the owner: cancels a request (queued: ended here; running: the caller's cancel). */
static int cancel_req(mcp_hub *h, int k)
{
    hub_req *q = &h->r[k];
    int took = 0;
    LOCK(h);
    if (q->state == RQ_QUEUED) {
        memset(&q->res, 0, sizeof q->res);
        q->res.outcome = MCP_HUB_R_CANCELLED;
        q->state = RQ_DONE;
        took = 1;
    } else if (q->state == RQ_RUNNING && !q->cancel) {
        q->cancel = 1;
        mcp_hub_caller_cancel(h->s[q->server].caller[q->caller]);
        took = 1;
    }
    UNLOCK(h);
    if (took) h->p->ops.wake_owner(h->p->ops.ctx);
    return took;
}

static void cancel_server(mcp_hub *h, int id)
{
    int k;
    for (k = 0; k < MCP_HUB_REQS; k++)
        if (st_of(h, k) != RQ_FREE && h->r[k].server == id) cancel_req(h, k);
}

int mcp_hub_remove(mcp_hub *h, int id)
{
    if (id < 0 || id >= MCP_HUB_MAX || h->s[id].state == MCP_HUB_S_FREE || h->s[id].state == MCP_HUB_S_REMOVING) return -1;
    set_state(h, id, MCP_HUB_S_REMOVING, "removed");
    cancel_server(h, id);
    h->p->ops.wake_owner(h->p->ops.ctx);
    return 0;
}

int mcp_hub_enable(mcp_hub *h, int id, int on)
{
    hub_srv *s;
    if (id < 0 || id >= MCP_HUB_MAX || h->s[id].state == MCP_HUB_S_FREE || h->s[id].state == MCP_HUB_S_REMOVING) return -1;
    s = &h->s[id];
    if (!on) {
        if (s->state != MCP_HUB_S_STOPPED) set_state(h, id, MCP_HUB_S_STOPPED, "disabled");
        cancel_server(h, id);
    } else if (s->state != MCP_HUB_S_LISTING) {
        s->delay = 500;
        set_state(h, id, MCP_HUB_S_LISTING, "listing its tools");
    }
    h->p->ops.wake_owner(h->p->ops.ctx);
    return 0;
}

int mcp_hub_refresh(mcp_hub *h, int id)
{
    if (id < 0 || id >= MCP_HUB_MAX || (h->s[id].state != MCP_HUB_S_READY && h->s[id].state != MCP_HUB_S_BACKOFF)) return -1;
    set_state(h, id, MCP_HUB_S_LISTING, "listing its tools again");
    h->p->ops.wake_owner(h->p->ops.ctx);
    return 0;
}

static int free_req(mcp_hub *h)
{
    int k;
    for (k = 0; k < MCP_HUB_REQS; k++)
        if (st_of(h, k) == RQ_FREE) return k;
    return -1;
}

static void queue(mcp_hub *h, int k)
{
    LOCK(h);
    h->r[k].state = RQ_QUEUED;
    UNLOCK(h);
    h->p->ops.wake_workers(h->p->ops.ctx);
}

int mcp_hub_call(mcp_hub *h, int id, const char *tool, const char *args, void *user, int *why)
{
    hub_srv *s;
    hub_req *q;
    int k;
    size_t n;
    *why = MCP_HUB_Q_OK;
    if (id < 0 || id >= MCP_HUB_MAX || h->s[id].state == MCP_HUB_S_FREE) { *why = MCP_HUB_Q_NOSERVER; return -1; }
    s = &h->s[id];
    if (s->state != MCP_HUB_S_READY || h->stopping) { *why = MCP_HUB_Q_NOTREADY; s->info.refused++; return -1; }
    if (!tool || !*tool || strlen(tool) >= MCP_HUB_TOOL) { *why = MCP_HUB_Q_BADARGS; s->info.refused++; return -1; }
    n = args ? strlen(args) : 2;
    if (n > MCP_HUB_ARGS_MAX) { *why = MCP_HUB_Q_BADARGS; s->info.refused++; return -1; }
    if (s->reqs >= MCP_HUB_PER_SERVER) { *why = MCP_HUB_Q_BUSY; s->info.refused++; return -1; }
    if ((k = free_req(h)) < 0) { *why = MCP_HUB_Q_FULL; s->info.refused++; return -1; }
    q = &h->r[k];
    memset(q, 0, sizeof *q);
    if (!(q->args = malloc(n + 1))) { *why = MCP_HUB_Q_NOMEM; s->info.refused++; return -1; }
    memcpy(q->args, args ? args : "{}", n + 1);
    q->argsz = n + 1;
    h->bytes += q->argsz;
    copy(q->tool, sizeof q->tool, tool);
    q->caller = -1;
    q->server = id;
    q->user = user;
    q->gen = s->gen;
    q->seq = ++h->seq;
    q->started = plat_ms(h->p);
    s->reqs++;
    s->info.calls++;
    queue(h, k);
    return k;
}

int mcp_hub_cancel(mcp_hub *h, int req)
{
    if (req < 0 || req >= MCP_HUB_REQS || h->r[req].internal) return 0;
    return cancel_req(h, req);
}

/* A tools/list answer: kept as the new catalog when it is one. NULL, or why not. */
static void free_catalog_scratch(mcp_hub *h)
{
    if (!h->nodes) return;
    free(h->nodes);
    h->nodes = NULL;
    h->bytes -= NODES * sizeof *h->nodes;
}

static const char *take_catalog(mcp_hub *h, hub_srv *s, const char *text, size_t len)
{
    mcp_doc d;
    int tools, i, n = 0, rc;
    char *copy;
    if (!h->nodes) {
        h->nodes = malloc(NODES * sizeof *h->nodes);
        if (!h->nodes) return "no memory for catalog parsing";
        h->ncap = NODES;
        h->bytes += NODES * sizeof *h->nodes;
    }
    if ((rc = mcp_json_parse(text, len, h->nodes, h->ncap, &d)) != MCP_JSON_OK)
        return rc == MCP_JSON_LIMIT ? "its tools list is too large for the hub" : "its tools list is not JSON";
    if (d.nodes[0].type != MCP_J_OBJ || (tools = mcp_json_get(&d, 0, "tools")) < 0 || d.nodes[tools].type != MCP_J_ARR)
        return "its tools/list answer has no tools";
    for (i = tools + 1; i < d.nodes[tools].end; i = d.nodes[i].end) n++;
    if (!(copy = malloc(len + 1))) return "no memory for its catalog";
    memcpy(copy, text, len);
    copy[len] = 0;
    if (s->catalog) { free(s->catalog); h->bytes -= s->catlen + 1; }
    s->catalog = copy;
    s->catlen = len;
    h->bytes += len + 1;
    s->ntools = n;
    return NULL;
}

static void backoff(mcp_hub *h, int id, const char *why)
{
    hub_srv *s = &h->s[id];
    char t[160];
    s->next = plat_ms(h->p) + (uint32_t)s->delay;
    copy(t, sizeof t - 32, why);
    append(decimal(append(t + strlen(t), "; listing again in "), (unsigned)s->delay), " ms");
    s->info.backoff_ms = s->delay;
    s->delay = s->delay * 2 > 10000 ? 10000 : s->delay * 2;
    set_state(h, id, MCP_HUB_S_BACKOFF, t);
}

static const char *why_of(int outcome)
{
    switch (outcome) {
    case MCP_HUB_R_CONNECT: return "unreachable (nothing sent)";
    case MCP_HUB_R_TIMEOUT: return "no answer in time";
    case MCP_HUB_R_CLOSED: return "the connection closed";
    case MCP_HUB_R_PROTOCOL: return "a protocol error";
    case MCP_HUB_R_LIMIT: return "an answer larger than its bound";
    case MCP_HUB_R_NONET: return "no network in the worker";
    case MCP_HUB_R_STALE: return "its session ended";
    case MCP_HUB_R_ERA: return "its protocol era could not be used";
    }
    return "it did not list its tools";
}

/* A tools/list ended: the server's next state. */
static void listed(mcp_hub *h, int id, const hub_req *q)
{
    hub_srv *s = &h->s[id];
    const char *w;
    char t[160];
    s->listing = -1;
    if (s->state != MCP_HUB_S_LISTING) return;             /* disabled, removed or stopped meanwhile */
    s->info.lists++;
    if (q->res.outcome == MCP_HUB_R_AUTH) { set_state(h, id, MCP_HUB_S_STOPPED, "the server refused its token (HTTP 401); not retried"); return; }
    if (q->res.outcome == MCP_HUB_R_TLS) { set_state(h, id, MCP_HUB_S_STOPPED, "TLS refused (certificate, name or handshake); not retried"); return; }
    if (q->res.outcome == MCP_HUB_R_CANCELLED) { backoff(h, id, "its listing was cancelled"); return; }
    if (q->res.outcome != MCP_HUB_R_OK) { backoff(h, id, why_of(q->res.outcome)); return; }
    if (q->res.kind != MCP_HUB_K_RESULT) { backoff(h, id, "it answered tools/list with an error"); return; }
    if ((w = take_catalog(h, s, q->res.text, q->res.len)) != NULL) { backoff(h, id, w); return; }
    s->gen++;
    s->delay = 500;
    s->info.backoff_ms = 0;
    {
        mcp_hub_event e;
        memset(&e, 0, sizeof e);
        e.kind = MCP_HUB_EV_CATALOG;
        e.server = id;
        e.name = s->name;
        e.gen = s->gen;
        e.ntools = s->ntools;
        emit(h, &e);
    }
    append(decimal(append(t, "ready: "), (unsigned)s->ntools), " tools");
    set_state(h, id, MCP_HUB_S_READY, t);
}

/* A call ended: delivered; the server's state follows what it says of the server. */
static void called(mcp_hub *h, int k)
{
    hub_req *q = &h->r[k];
    hub_srv *s = &h->s[q->server];
    mcp_hub_event e;
    memset(&e, 0, sizeof e);
    e.kind = MCP_HUB_EV_DONE;
    e.server = q->server;
    e.name = s->name;
    e.gen = q->gen;
    e.req = k;
    e.user = q->user;
    e.outcome = q->res.outcome;
    e.effect = q->res.effect;
    e.kind_of = q->res.kind;
    e.answer = q->res.kind != MCP_HUB_K_NONE ? q->res.text : NULL;
    e.len = q->res.kind != MCP_HUB_K_NONE ? q->res.len : 0;
    e.ms = plat_ms(h->p) - q->started;
    if (q->res.outcome == MCP_HUB_R_OK) s->info.ok++;
    else if (q->res.outcome == MCP_HUB_R_CANCELLED) s->info.cancelled++;
    else s->info.failed++;
    emit(h, &e);
    if (s->state != MCP_HUB_S_READY) return;
    if (q->res.outcome == MCP_HUB_R_AUTH) {
        set_state(h, q->server, MCP_HUB_S_STOPPED, "the server refused its token (HTTP 401); not retried");
        cancel_server(h, q->server);
    } else if (q->res.outcome == MCP_HUB_R_TLS) {
        set_state(h, q->server, MCP_HUB_S_STOPPED, "TLS refused (certificate, name or handshake); not retried");
        cancel_server(h, q->server);
    } else if (q->res.outcome == MCP_HUB_R_CONNECT) {     /* gone: list again once it answers */
        backoff(h, q->server, "unreachable (nothing sent)");
        cancel_server(h, q->server);
    }
}

long mcp_hub_service(mcp_hub *h)
{
    int k, i;
    long wait = -1;
    uint32_t now;
#ifdef MCP_HUB_NATIVE
    uint32_t started = plat_ms(h->p);
#endif
    for (k = 0; k < MCP_HUB_REQS; k++) {
        hub_req *q = &h->r[k];
        hub_srv *s;
        int st;
        LOCK(h);
        st = q->state;
#ifdef MCP_HUB_NATIVE
        if (st == RQ_QUEUED) {
            int32_t left = (int32_t)(q->started + (uint32_t)h->s[q->server].cfg.timeout_ms - started);
            if (left <= 0) {
                memset(&q->res, 0, sizeof q->res);
                q->res.outcome = MCP_HUB_R_TIMEOUT;
                st = q->state = RQ_DONE;
            } else if (wait < 0 || left < wait) wait = left;
        }
#endif
        UNLOCK(h);
        if (st != RQ_DONE) continue;
        s = &h->s[q->server];
        if (q->internal) listed(h, q->server, q);
        else called(h, k);
        LOCK(h);                    /* the caller's answer is no longer needed: both free again */
        if (q->caller >= 0) s->busy[q->caller] = 0;
        q->state = RQ_FREE;
        UNLOCK(h);
        if (q->args) { wipe(q->args, q->argsz); free(q->args); h->bytes -= q->argsz; q->args = NULL; }
        s->reqs--;
        h->p->ops.wake_workers(h->p->ops.ctx);
    }
    now = plat_ms(h->p);
    for (i = 0; i < MCP_HUB_MAX; i++) {
        hub_srv *s = &h->s[i];
        if (s->state == MCP_HUB_S_REMOVING && !s->reqs) {
            mcp_hub_event e;
            char name[MCP_HUB_NAME];
            memcpy(name, s->name, sizeof name);
            free_server(h, s);
            memset(&e, 0, sizeof e);
            e.kind = MCP_HUB_EV_REMOVED;
            e.server = i;
            e.name = name;
            emit(h, &e);
            continue;
        }
        if (h->stopping) continue;
        if (s->state == MCP_HUB_S_BACKOFF) {
            int32_t left = (int32_t)(s->next - now);
            if (left > 0) { if (wait < 0 || left < wait) wait = left; continue; }
            set_state(h, i, MCP_HUB_S_LISTING, "listing its tools");
        }
        if (s->state == MCP_HUB_S_LISTING && s->listing < 0) {
            hub_req *q;
            if (s->reqs >= MCP_HUB_PER_SERVER || (k = free_req(h)) < 0) { if (wait < 0 || wait > 100) wait = 100; continue; }
            q = &h->r[k];
            memset(q, 0, sizeof *q);
            q->internal = 1;
            q->server = i;
            q->caller = -1;
            q->seq = ++h->seq;
            q->started = now;
            s->listing = k;
            s->reqs++;
            queue(h, k);
#ifdef MCP_HUB_NATIVE
            if (wait < 0 || s->cfg.timeout_ms < wait) wait = s->cfg.timeout_ms;
#endif
        }
    }
    if (h->nodes) {
        for (i = 0; i < MCP_HUB_MAX && h->s[i].state == MCP_HUB_S_FREE; i++) ;
        if (i == MCP_HUB_MAX) free_catalog_scratch(h);
    }
    return wait;
}

int mcp_hub_info_of(const mcp_hub *h, int id, mcp_hub_info *out)
{
    const hub_srv *s;
    int k;
    if (id < 0 || id >= MCP_HUB_MAX || h->s[id].state == MCP_HUB_S_FREE) return -1;
    s = &h->s[id];
    *out = s->info;
    out->state = s->state;
    out->gen = s->gen;
    out->ntools = s->ntools;
    out->running = out->queued = 0;
    for (k = 0; k < MCP_HUB_REQS; k++)
        if (h->r[k].server == id && !h->r[k].internal) {
            int st = st_of(h, k);
            if (st == RQ_RUNNING) out->running++;
            else if (st == RQ_QUEUED) out->queued++;
        }
    return 0;
}

int mcp_hub_catalog(const mcp_hub *h, int id, const char **text, size_t *len)
{
    if (id < 0 || id >= MCP_HUB_MAX || !h->s[id].catalog || !h->s[id].gen) return -1;
    *text = h->s[id].catalog;
    *len = h->s[id].catlen;
    return 0;
}

size_t mcp_hub_bytes(const mcp_hub *h) { return h->bytes; }

void mcp_hub_stop(mcp_hub *h)
{
    int i, busy;
    h->stopping = 1;
    for (i = 0; i < MCP_HUB_MAX; i++)
        if (h->s[i].state != MCP_HUB_S_FREE) cancel_server(h, i);
    for (;;) {                              /* each run is bounded by its timeout; each end wakes this */
        fd_set r, w;
        mcp_hub_service(h);
        busy = 0;
        LOCK(h);
        for (i = 0; i < MCP_HUB_REQS; i++) busy |= h->r[i].state != RQ_FREE;
        UNLOCK(h);
        if (!busy) break;
        FD_ZERO(&r);
        FD_ZERO(&w);
        plat_select(h->p, 0, &r, &w, 200);
    }
    LOCK(h);
    h->quit = 1;
    UNLOCK(h);
    h->p->ops.wake_workers(h->p->ops.ctx);
    plat_workers_join(h->p);
    for (i = 0; i < MCP_HUB_MAX; i++)
        if (h->s[i].state != MCP_HUB_S_FREE) free_server(h, &h->s[i]);
    free_catalog_scratch(h);
}
