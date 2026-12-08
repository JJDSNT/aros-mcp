/* mcp.library, L4 of ISSUE-0012: a client call through the library. Independent of the
 * server side: no endpoint, nothing of the loop.
 *
 * Ownership. A call is one block, allocated by the library at creation from the sizes asked
 * for (request, answer, list, nodes), freed at dispose; nothing later. One task runs it at a
 * time, and owns the answer until its next run or the dispose. The system allocates on its own
 * for each run: bsdsocket.library's base and a socket, in the running task, signals and a timer
 * request (plat_init()).
 *
 * Cancellation is told for a named operation: a run is (call, turn), the turn grows with every
 * run and has 64 bits. Any task may cancel a turn: while it runs, the cancel decides the outcome
 * at once and the socket is closed, which tells the server; before it starts, the run ends
 * without sending anything; after it ended, or for another turn, the cancel does nothing and
 * says so. The outcome is decided once, under the call's semaphore, by whoever comes first:
 * the run's end, or the cancel.
 *
 * TLS (ISSUE-0013 T4): with MCPC_TlsCA, mcptls.library is opened at creation and closed at
 * dispose; its block and the PEM copy are part of the call's block. Each run makes its client in
 * the running task and frees it before the run ends, whatever the outcome; the deadline and the
 * cancel cover the handshake as the rest. A run whose task died with the client alive (L5) leaves
 * the block to the library that lists its arena: such a call is never freed (ADR 006).
 *
 * Eras (ISSUE-0021): MCPC_Era, auto by default. The era found, and a legacy session id, stay in
 * the call across runs; a run never sends twice what it was asked for (see mcp_run_call). No
 * DELETE ends a legacy session at dispose (dispose may run in a task without the network). */
#include "mcplib_int.h"
#include "../net/mcp_call.h"
#include "../tls/mcptls.h"
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/utility.h>
#include <string.h>

#define ALIGN16(n) (((n) + 15) & ~(size_t)15)
#define CALL_MAGIC 0x4d43434cUL

enum { CS_IDLE, CS_SETUP, CS_RUNNING, CS_CLEANUP, CS_ABANDONED };

struct mcp_ccall {
    struct MinNode link;            /* in the library's list (L5); first */
    ULONG magic;
    struct McpBase *base;
    ULONG runner;                   /* GetETaskID() of the task running it */
    struct SignalSemaphore sem;
    int state;
    uint64_t turn, cancel_turn;     /* the current or last run; a turn cancelled ahead */
    int decided, outcome;           /* of the current run */
    int effect, kind, status;
    int precise_send, sending;
    uint32_t elapsed;
    long timeout;
    uint32_t ip;
    uint16_t port;
    char host[MCP_HTTP_HOST_BYTES], *path;
    mcp_peer peer;
    plat net;                       /* valid while CS_RUNNING */
    char *req, *ans, *lst;
    size_t reqcap, anscap, lstcap;
    mcp_node *nodes, *lnodes;
    int ncap, lncap;
    mcp_doc doc;
    int node;
    struct Library *tlsbase;        /* T4: mcptls.library, when TLS */
    void *tlsmem, *tls;             /* its block; the client of the running run */
    size_t tlssize;
    char *ca, *tlsname;             /* both in the block, when TLS */
    const char *tlswhy;             /* the last run's, static in mcptls.library */
    ULONG tlsflags;
    mcp_era era;                    /* ISSUE-0021: the server's era and legacy session, across runs */
#ifdef MCP_TEST_CALL_LIFETIME
    void (*test_gate)(int after_decision);
#endif
    char token[MCP_TOKEN_MAX + 1];  /* ADR 015: "" none; wiped when freed */
};

static void hostport(char *b, size_t cap, uint32_t ip, unsigned port)
{
    size_t n = 0;
    int i, k;
    char d[6];
    for (i = 3; i >= 0; i--) {
        unsigned v = ip >> (i * 8) & 255;
        k = 0;
        do d[k++] = (char)('0' + v % 10); while ((v /= 10) && k < 3);
        while (k && n + 1 < cap) b[n++] = d[--k];
        if (i && n + 1 < cap) b[n++] = '.';
    }
    if (n + 7 < cap) {
        b[n++] = ':';
        k = 0;
        do d[k++] = (char)('0' + port % 10); while ((port /= 10) && k < 5);
        while (k) b[n++] = d[--k];
    }
    b[n] = 0;
}

static mcp_ccall *valid(void *h)
{
    mcp_ccall *c = h;
    return c && c->magic == CALL_MAGIC ? c : NULL;
}

mcp_ccall *call_create(struct McpBase *b, struct TagItem *tags)
{
    const char **why = (const char **)GetTagData(MCPC_Error, 0, tags);
    size_t reqcap = GetTagData(MCPC_Request, 8192, tags), anscap = GetTagData(MCPC_Answer, 65536, tags);
    size_t lstcap = GetTagData(MCPC_List, 65536, tags), size;
    int ncap = (int)GetTagData(MCPC_Nodes, 2048, tags), lncap = (int)GetTagData(MCPC_ListNodes, 2048, tags);
    ULONG port = GetTagData(MCPC_Port, 8765, tags), mode = GetTagData(MCPC_Era, MCPC_ERA_AUTO, tags);
    const char *host = (const char *)GetTagData(MCPC_Host, 0, tags);
    const char *ca = (const char *)GetTagData(MCPC_TlsCA, 0, tags), *tname = (const char *)GetTagData(MCPC_TlsName, 0, tags);
    const char *token = (const char *)GetTagData(MCPC_AuthToken, 0, tags);
    size_t calen = 0, tlssize = 0;
    struct Library *tlsbase = NULL;
    mcp_ccall *c;
    char *m;
    if (why) *why = NULL;
    if (reqcap < 512 || reqcap > 0x100000 || anscap < 1024 || anscap > 0x1000000 || lstcap > 0x1000000 ||
        ncap < 16 || ncap > 0xFFFF || lncap < 0 || lncap > 0xFFFF || port < 1 || port > 65535 || (lstcap && lncap < 16) ||
        mode > MCPC_ERA_LEGACY) {
        if (why) *why = "invalid sizes, port or era";
        return NULL;
    }
    if (token && !mcp_http_token_ok(token)) {
        if (why) *why = "invalid token: 16 to 256 characters of letters, digits, -._~+/ (and = at the end)";
        return NULL;
    }
    if (ca) {
        calen = strlen(ca) + 1;
        if (calen > 65537 || (tname && (!*tname || strlen(tname) > 255))) {
            if (why) *why = "TLS: authorities at most 64 KB, a name of 1 to 255 bytes";
            return NULL;
        }
        if (!(tlsbase = OpenLibrary(MCPTLS_NAME, 0))) { if (why) *why = "TLS asked for, and no mcptls.library"; return NULL; }
        tlssize = TlsSize(tlsbase, 1, 0);
    }
    size = ALIGN16(sizeof *c) + ALIGN16(reqcap) + ALIGN16(anscap) + ALIGN16(lstcap) +
           ALIGN16((size_t)ncap * sizeof(mcp_node)) + ALIGN16((size_t)lncap * sizeof(mcp_node)) + ALIGN16(tlssize) + ALIGN16(calen) + (tlsbase ? 256 : 0);
    if (!(m = AllocVec(size, MEMF_ANY | MEMF_CLEAR))) {
        if (tlsbase) CloseLibrary(tlsbase);
        if (why) *why = "no memory for the call";
        return NULL;
    }
    c = (mcp_ccall *)m;                 m += ALIGN16(sizeof *c);
    c->req = m;                         m += ALIGN16(reqcap);
    c->ans = m;                         m += ALIGN16(anscap);
    c->lst = lstcap ? m : NULL;         m += ALIGN16(lstcap);
    c->nodes = (mcp_node *)m;           m += ALIGN16((size_t)ncap * sizeof(mcp_node));
    c->lnodes = lncap ? (mcp_node *)m : NULL; m += ALIGN16((size_t)lncap * sizeof(mcp_node));
    if (tlsbase) {
        c->tlsbase = tlsbase;
        c->tlsmem = m;                  m += ALIGN16(tlssize);
        c->tlssize = tlssize;
        c->ca = m;                      m += ALIGN16(calen);
        CopyMem((APTR)ca, c->ca, calen);
        c->tlsname = m;
    }
    c->reqcap = reqcap; c->anscap = anscap; c->lstcap = lstcap; c->ncap = ncap; c->lncap = lncap;
    c->ip = GetTagData(MCPC_Address, 0x7F000001, tags);
    c->port = (uint16_t)port;
    c->timeout = (long)GetTagData(MCPC_TimeoutMs, 35000, tags);
    if (host) {
        size_t n = 0;
        while (host[n] && n + 1 < sizeof c->host) { c->host[n] = host[n]; n++; }
        c->host[n] = 0;
    } else hostport(c->host, sizeof c->host, c->ip, port);
    if (tlsbase) {                      /* the name verified: given, or the Host header's host */
        const char *src = tname ? tname : c->host;
        size_t n = 0;
        while (src[n] && (tname || src[n] != ':') && n + 1 < 256) { c->tlsname[n] = src[n]; n++; }
        c->tlsname[n] = 0;
    }
    c->peer.name = (const char *)GetTagData(MCPC_Name, (IPTR)"mcp.library", tags);
    c->peer.version = (const char *)GetTagData(MCPC_Version, (IPTR)"0", tags);
    c->peer.host = c->host;
    c->peer.path = (const char *)GetTagData(MCPC_Path, (IPTR)"/mcp", tags);
    c->era.mode = (int)mode;
    if (token) {
        size_t n = 0;
        while (token[n]) { c->token[n] = token[n]; n++; }
        c->token[n] = 0;
        c->peer.bearer = c->token;
    }
#ifdef MCP_TEST_CALL_LIFETIME
    c->test_gate = (void (*)(int))GetTagData(MCPC_TestGate, 0, tags);
#endif
    InitSemaphore(&c->sem);
    c->magic = CALL_MAGIC;
    c->outcome = MCPR_NONE;
    c->base = b;
    Forbid();
    AddTail((struct List *)&b->b_calls, (struct Node *)&c->link);
    b->b_ncalls++;
    Permit();
    return c;
}

/* Called with the semaphore held. Publish idle only after the runner's last
 * resource access, and return a snapshot even if the next turn starts now. */
static LONG finish(mcp_ccall *c)
{
    LONG outcome = c->outcome;
    Forbid();
    c->state = CS_IDLE;
    c->base->b_running--;
    c->runner = 0;
    ReleaseSemaphore(&c->sem);
    Permit();
    return outcome;
}

static void wipe(void *memory, size_t length)
{
    volatile char *bytes = memory;
    while (length--) *bytes++ = 0;
}

/* Enter with the semaphore held and a terminal decision. Cleanup may block
 * in another library, so keep the handle busy but let observers take the lock. */
static LONG cleanup(mcp_ccall *c)
{
    c->state = CS_CLEANUP;
    ReleaseSemaphore(&c->sem);
#ifdef MCP_TEST_CALL_LIFETIME
    if (c->test_gate) c->test_gate(1);
#endif
    plat_done(&c->net);
    if (c->peer.bearer) wipe(c->req, c->reqcap);
    ObtainSemaphore(&c->sem);
    return finish(c);
}

/* Decides the outcome once; the first decision stays. Under the semaphore. */
static void decide(mcp_ccall *c, int outcome, int effect)
{
    if (c->decided) return;
    c->decided = 1;
    c->outcome = outcome;
    c->effect = effect;
}

/* Cancellation and the first attempted requested write share the
 * semaphore. A winning cancel before this point proves no invocation. */
static int permit_send(void *arg)
{
    mcp_ccall *c = arg;
    int allowed;
    ObtainSemaphore(&c->sem);
    allowed = !c->decided;
    if (allowed) c->sending = 1;
    ReleaseSemaphore(&c->sem);
    return allowed;
}

static int code(int rc)
{
    switch (rc) {
    case MCP_CALL_OK: return MCPR_OK;
    case MCP_CALL_CONNECT: return MCPR_CONNECT;
    case MCP_CALL_TIMEOUT: return MCPR_TIMEOUT;
    case MCP_CALL_BREAK: return MCPR_CANCELLED;
    case MCP_CALL_LIMIT: return MCPR_LIMIT;
    case MCP_CALL_SEND: case MCP_CALL_CLOSED: return MCPR_CLOSED;
    case MCP_CALL_TLS: return MCPR_TLS;
    }
    return MCPR_PROTOCOL;
}

/* The run's network part is the shared one (mcp_run_call, ISSUE-0021): the era found once and
 * kept in the call, the tools/list pages for a tools/call's schema, the request; nothing asked for
 * is sent twice. */
static LONG run(mcp_ccall *c, const char *method, const char *tool, const char *args,
                const uint32_t *deadline)
{
    int rc = MCP_CALL_OK;
    mcp_run r;
    mcp_era era;
    mcp_peer peer;
    const char *tlswhy = NULL;
    ULONG tlsflags = 0;
    if (!(c = valid(c)) || !method) return MCPR_BADARGS;
    ObtainSemaphore(&c->sem);
    /* An abandoned TLS arena is still registered in mcptls.library. */
    if (c->state == CS_ABANDONED && !c->tls) c->state = CS_IDLE;
    if (c->state != CS_IDLE) { ReleaseSemaphore(&c->sem); return MCPR_BUSY; }
    c->turn++;
    c->decided = 0;
    c->precise_send = deadline != NULL;
    c->sending = 0;
    c->outcome = MCPR_NONE;
    c->kind = MCP_C_INVALID;
    c->status = 0;
    c->elapsed = 0;
    c->tlswhy = NULL;
    c->tlsflags = 0;
    if (c->cancel_turn == c->turn) {                /* told before it began: nothing is sent */
        decide(c, MCPR_CANCELLED, MCPF_NONE);
        ReleaseSemaphore(&c->sem);
        return MCPR_CANCELLED;
    }
    c->state = CS_SETUP;
    Forbid();                                       /* running: not quiescent (L5) */
    c->runner = GetETaskID(FindTask(NULL));
    c->base->b_running++;
    Permit();
    ReleaseSemaphore(&c->sem);

#ifdef MCP_TEST_CALL_LIFETIME
    if (c->test_gate) c->test_gate(0);
#endif
    if (!plat_init(&c->net)) {
        ObtainSemaphore(&c->sem);
        decide(c, MCPR_NONET, MCPF_NONE);
        return finish(c);
    }
    ObtainSemaphore(&c->sem);
    if (c->decided) return cleanup(c);              /* cancelled while setting up */
    c->state = CS_RUNNING;                          /* from here a cancel may stop the net */
    era = c->era;
    peer = c->peer;
    ReleaseSemaphore(&c->sem);

    memset(&r, 0, sizeof r);
    r.kind = MCP_C_INVALID;
    if (deadline) {
        r.permit_send = permit_send;
        r.permit_arg = c;
    }
    r.p = &c->net;
    r.ip = c->ip;
    r.port = c->port;
    r.peer = &peer;
    r.era = &era;
    r.timeout = c->timeout;
    r.req = c->req; r.reqcap = c->reqcap;
    r.ans = c->ans; r.anscap = c->anscap; r.nodes = c->nodes; r.ncap = c->ncap;
    r.lst = c->lst; r.lstcap = c->lstcap; r.lnodes = c->lnodes; r.lncap = c->lncap;
    if (c->tlsbase) {                               /* this run's client, in this task */
        APTR t = NULL;
        const char *w = (const char *)TlsClientInit(c->tlsbase, c->tlsmem, c->tlssize, 0, c->ca, &t);
        if (w) { tlswhy = w; rc = MCP_CALL_TLS; }
        else {
            c->tls = t;
            if (TlsClientName(c->tlsbase, t, c->tlsname)) { tlswhy = "TLS: the name to verify was refused"; rc = MCP_CALL_TLS; }
            r.tls = (const mcp_transport *)TlsTransport(c->tlsbase, t);
        }
    }
    if (rc == MCP_CALL_OK && deadline) {
        r.timeout = (int32_t)(*deadline - plat_ms(&c->net));
        if (r.timeout <= 0) rc = MCP_CALL_TIMEOUT;
    }
    if (rc == MCP_CALL_OK) rc = mcp_run_call(&r, method, tool, args);
    if (c->tls) {                                   /* freed by this task, whatever the outcome */
        if (rc == MCP_CALL_TLS && !tlswhy) {
            tlswhy = (const char *)TlsClientWhy(c->tlsbase, c->tls);
            tlsflags = (ULONG)TlsQuery(c->tlsbase, c->tls, MCPTLS_Q_FLAGS);
        }
        TlsFree(c->tlsbase, c->tls);
        c->tls = NULL;
    }

    ObtainSemaphore(&c->sem);
    c->era = era;
    c->doc = r.doc;
    c->node = r.node;
    c->kind = r.kind;
    c->status = r.status;
    c->elapsed = r.elapsed;
    c->tlswhy = tlswhy;
    c->tlsflags = tlsflags;
    if (rc == MCP_CALL_REJECTED) decide(c, MCPR_REJECTED, MCPF_NONE);
    else if (rc == MCP_CALL_BADARGS) decide(c, MCPR_BADARGS, MCPF_NONE);
    else if (rc == MCP_CALL_STALE) decide(c, MCPR_STALE, MCPF_NONE);    /* refused before carried out */
    else if (rc == MCP_CALL_ERA) decide(c, MCPR_ERA, MCPF_NONE);
    else if (rc == MCP_CALL_AUTH) decide(c, MCPR_AUTH, MCPF_NONE);  /* refused before carried out */
    else if (rc == MCP_CALL_OK && c->kind == MCP_C_INVALID) decide(c, MCPR_PROTOCOL, MCPF_UNKNOWN);
    else if (rc == MCP_CALL_OK) decide(c, MCPR_OK, MCPF_DONE);
    else decide(c, code(rc), !r.sent || rc == MCP_CALL_CONNECT || rc == MCP_CALL_TLS ? MCPF_NONE : MCPF_UNKNOWN);
    if (c->outcome != MCPR_OK) c->kind = MCP_C_INVALID;  /* a cancelled answer is not given */
    return cleanup(c);
}

LONG call_run(mcp_ccall *c, const char *method, const char *tool, const char *args)
{
    return run(c, method, tool, args, NULL);
}

LONG call_run_until(mcp_ccall *c, const char *method, const char *tool, const char *args, uint32_t deadline)
{
    return run(c, method, tool, args, &deadline);
}

LONG call_cancel(mcp_ccall *c, const uint64_t *turn)
{
    LONG r = 0;
    if (!(c = valid(c)) || !turn) return 0;
    ObtainSemaphore(&c->sem);
    if (*turn == c->turn && (c->state == CS_SETUP || c->state == CS_RUNNING) && !c->decided) {
        decide(c, MCPR_CANCELLED,
               c->state == CS_RUNNING && (!c->precise_send || c->sending) ? MCPF_UNKNOWN : MCPF_NONE);
        if (c->state == CS_RUNNING) plat_stop(&c->net);
        r = 1;
    } else if (*turn == c->turn + 1 && c->state == CS_IDLE && c->cancel_turn != *turn) {
        c->cancel_turn = *turn;                     /* the next run ends before it sends */
        r = 1;
    }
    ReleaseSemaphore(&c->sem);
    return r;
}

LONG call_turn(mcp_ccall *c, uint64_t *out)
{
    if (!(c = valid(c)) || !out) return 0;
    ObtainSemaphore(&c->sem);
    *out = c->state == CS_IDLE || c->state == CS_ABANDONED ? c->turn + 1 : c->turn;
    ReleaseSemaphore(&c->sem);
    return 1;
}

IPTR call_query(mcp_ccall *c, ULONG what)
{
    IPTR r = (IPTR)-1;
    if (!(c = valid(c))) return r;
    ObtainSemaphore(&c->sem);
    switch (what) {
    case MCPQC_OUTCOME: r = (IPTR)c->outcome; break;
    case MCPQC_KIND: r = (IPTR)(c->kind == MCP_C_RESULT ? 1 : c->kind == MCP_C_ERROR ? 2 : 0); break;
    case MCPQC_STATUS: r = (IPTR)c->status; break;
    case MCPQC_EFFECT: r = (IPTR)c->effect; break;
    case MCPQC_ELAPSED: r = (IPTR)c->elapsed; break;
    case MCPQC_RUNNING: r = (IPTR)(c->state == CS_SETUP || c->state == CS_RUNNING || c->state == CS_CLEANUP); break;
    case MCPQC_TLS_FLAGS: r = (IPTR)c->tlsflags; break;
    case MCPQC_TLS_WHY: r = (IPTR)c->tlswhy; break;
    case MCPQC_ERA: r = (IPTR)c->era.era; break;
    case MCPQC_PROBES: r = (IPTR)c->era.probes; break;
    case MCPQC_INITS: r = (IPTR)c->era.inits; break;
    case MCPQC_ERA_WHY: r = (IPTR)c->era.why; break;
    case MCPQC_FALLBACKS: r = (IPTR)c->era.fallbacks; break;
    case MCPQC_PROBE_STATUS: r = (IPTR)c->era.probe_status; break;
    case MCPQC_PROBE_CODE: r = (IPTR)c->era.probe_code; break;
    case MCPQC_RESETS: r = (IPTR)c->era.resets; break;
    case MCPQC_RESET_WHY: r = (IPTR)c->era.reset_why; break;
    case MCPQC_RESET_STATUS: r = (IPTR)c->era.reset_status; break;
    case MCPQC_RESET_CODE: r = (IPTR)c->era.reset_code; break;
    }
    ReleaseSemaphore(&c->sem);
    return r;
}

/* The JSON of the result or error object, in the call's block, until its next run. */
LONG call_answer(mcp_ccall *c, const char **text, ULONG *len)
{
    mcp_span s;
    if (!(c = valid(c)) || !text || !len) return 0;
    ObtainSemaphore(&c->sem);
    if ((c->state != CS_IDLE) || c->outcome != MCPR_OK || c->kind == MCP_C_INVALID) {
        ReleaseSemaphore(&c->sem);
        return 0;
    }
    s = mcp_json_raw(&c->doc, c->node);
    ReleaseSemaphore(&c->sem);
    *text = s.p;
    *len = (ULONG)s.n;
    return 1;
}

/* The block goes back, and mcptls.library is closed; unless a dead runner left its TLS client
 * alive: mcptls.library still lists the arena inside this block, so the block stays (ADR 006). */
static void release(mcp_ccall *c)
{
    if (c->tls) return;
    if (c->tlsbase) CloseLibrary(c->tlsbase);
    if (c->peer.bearer) wipe(c->req, c->reqcap);
    wipe(c->token, sizeof c->token);
    FreeVec(c);
}

LONG call_dispose(mcp_ccall *c)
{
    if (!c) return 1;
    if (!(c = valid(c))) return 0;
    ObtainSemaphore(&c->sem);
    if (c->state != CS_IDLE && c->state != CS_ABANDONED) { ReleaseSemaphore(&c->sem); return 0; }
    c->magic = 0;
    ReleaseSemaphore(&c->sem);
    Forbid();
    Remove((struct Node *)&c->link);
    if (c->base->b_ncalls) c->base->b_ncalls--;
    Permit();
    release(c);
    return 1;
}

/* L5, under Forbid(): its runner is gone. The run will never go on; it is no longer running,
 * and no cancel signals the dead task (the state is not SETUP nor RUNNING any more). Its
 * system resources were the dead task's. */
void call_task_gone(mcp_ccall *c, ULONG id)
{
    if (c->runner != id || (c->state != CS_SETUP && c->state != CS_RUNNING && c->state != CS_CLEANUP)) return;
    c->state = CS_ABANDONED;
    c->decided = 1;
    c->outcome = MCPR_NONE;
    c->runner = 0;
    if (c->base->b_running) c->base->b_running--;
}

void call_free(mcp_ccall *c) { c->magic = 0; release(c); }
