/* mcp.library, L2 of ISSUE-0012: an endpoint through the library. The same loop and core
 * as the linked programs; what is added is who owns what:
 *
 * - Memory: one block per endpoint, AllocVec()ed by the library at creation from the
 *   profile and the tool counts asked for, freed at dispose. Nothing of the library's is
 *   allocated after creation. The system allocates on its own: the endpoint's process and
 *   the workers (stacks, dos), bsdsocket.library (its per-task base, sockets), timer.device
 *   requests made by plat_init().
 * - Tasks: a process the library creates for each endpoint owns the sockets (bsdsocket is
 *   per task), runs the loop and starts the workers. The caller neither polls nor owns a
 *   socket. A plain tool's function runs in a worker.
 * - Lifetime: an endpoint is a hold on the library from creation to dispose; expunge is
 *   refused while one exists, whoever created it and whether that task lives. Started is
 *   not running: EpStart returns once the port listens and the workers are up, or failed.
 *   The process leaves under Forbid(), so the library's code stays until it is gone.
 * - TLS (ISSUE-0013 T3): with MCPA_TlsCert, mcptls.library is opened at creation and closed at
 *   dispose; its block (sized by it) and the PEM texts are part of the endpoint's block. The TLS
 *   instance lives for one run: made in EpStart, in the caller's task, and freed by the endpoint's
 *   process once its loop has ended, before it leaves; so what L5 frees under Forbid() never
 *   holds TLS state. Without MCPA_TlsCert nothing of TLS is opened. */
#include "mcplib_int.h"
#include "../core/mcp_host.h"
#include "../app/mcp_publish.h"
#include "../tls/mcptls.h"
#include "../core/mcp_http.h"
#include <stddef.h>
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>

#define ALIGN16(n) (((n) + 15) & ~(size_t)15)
#define DEF_TOOLS 4
#define DEF_NODES 32
#define SESS_MAGIC 0x4d435353UL

/* A provider session as the library keeps it: the core's session, which endpoint it belongs
 * to, and whom to signal. The magic tells a session handle from anything else. */
struct mcp_sess {
    ULONG magic;
    struct mcp_ep *ep;
    struct Task *volatile task;     /* the provider's, while it may be woken */
    volatile ULONG mask;
    volatile ULONG task_id;         /* its identity (L5) */
    volatile int dead;              /* its task went; the endpoint's process declares it gone */
    int slot;
    mcp_session s;
};

struct mcp_ep {
    struct MinNode node;            /* in the library's list (L5) */
    struct McpBase *base;
    ULONG creator;                  /* GetETaskID() of the task that made it */
    volatile int orphaned;          /* its creator is gone, or let go of the library */
    mcp_profile prof;
    mcp_loop_config cfg;
    mcp_server server;
    mcp_tool *tools;
    mcp_tool **table;
    mcp_node *snodes;
    int max_tools, snodes_cap, snodes_used;
    void *loopmem;
    size_t loopsize, blocksize;
    mcp_loop *loop;
    plat net;
    const char *hosts[9];           /* 3 fixed, 5 filled by the publication, NULL */
    char hostbuf[3][80];
    struct Task *volatile waiter;   /* told when the state changes */
    volatile ULONG waitmask;
    volatile int state, result;
    const char *why;
    unsigned long counts[6];        /* of the last run */
    unsigned long eras[3];          /* modern, legacy, version refused, of the last run */
    unsigned long auth_refused;     /* ADR 015, of the last run */
    char token[MCP_TOKEN_MAX + 1];  /* ADR 015: "" none; wiped when freed */
    /* Provider sessions (L3); all in this block, none unless asked for. */
    int nsess, ncalls;
    size_t callbytes;
    struct mcp_sess *sess;
    mcp_session **stable;
    mcp_account *accounts;
    mcp_ledger ledger;
    mcp_host host;
    int hosted, pending_account, max_quarantine, max_failures;
    struct SignalSemaphore opensem;  /* one opening at a time per endpoint */
    mcp_publish pub;                /* ISSUE-0014; publishing when pub.name is set */
    struct Library *tlsbase;        /* ISSUE-0013 T3: mcptls.library, when TLS */
    void *tlsmem, *tls;             /* its block; the instance of this run */
    size_t tlssize;
    char *cert, *key;               /* copies, in the block */
    unsigned long tlscounts[3];     /* handshakes, failed, refused, of the last run */
    size_t tlspeak;
};

/* Text without the C library: s, then a decimal port. */
static void wipe(char *p, size_t n)     /* ADR 015: a token does not outlive its block */
{
    volatile char *v = p;
    while (n--) *v++ = 0;
}

static void hostport(char *b, size_t cap, const char *s, unsigned port)
{
    size_t n = 0;
    char d[6];
    int k = 0;
    while (*s && n + 7 < cap) b[n++] = *s++;
    b[n++] = ':';
    do d[k++] = (char)('0' + port % 10); while ((port /= 10) && k < 5);
    while (k) b[n++] = d[--k];
    b[n] = 0;
}

static void tell(mcp_ep *e)
{
    Forbid();
    if (e->waiter) Signal(e->waiter, e->waitmask);
    Permit();
}

mcp_ep *ep_create(struct McpBase *b, struct TagItem *tags)
{
    mcp_profile prof;
    mcp_ep *e;
    const char **why = (const char **)GetTagData(MCPA_Error, 0, tags);
    int max_tools, nodes, nsess, ncalls, naccounts;
    size_t loopsize, size, sesssize, callbytes;
    char *m;
    const char *host, *cert, *key, *token;
    size_t certlen, keylen, tlssize;
    struct Library *tlsbase;
    ULONG port;

    prof = GetTagData(MCPA_Small, FALSE, tags) ? mcp_profile_small : mcp_profile_default;
    prof.conns = (int)GetTagData(MCPA_Conns, prof.conns, tags);
    prof.workers = (int)GetTagData(MCPA_Workers, prof.workers, tags);
    prof.max_sync = (int)GetTagData(MCPA_MaxSync, prof.max_sync, tags);
    prof.head = GetTagData(MCPA_Head, prof.head, tags);
    prof.body = GetTagData(MCPA_Body, prof.body, tags);
    prof.out = GetTagData(MCPA_Out, prof.out, tags);
    prof.nodes = (int)GetTagData(MCPA_Nodes, prof.nodes, tags);
    prof.stack = GetTagData(MCPA_Stack, prof.stack, tags);
    max_tools = (int)GetTagData(MCPA_MaxTools, DEF_TOOLS, tags);
    nodes = (int)GetTagData(MCPA_SchemaNodes, (ULONG)max_tools * DEF_NODES, tags);
    port = GetTagData(MCPA_Port, 8765, tags);
    nsess = (int)GetTagData(MCPA_Sessions, 0, tags);
    ncalls = (int)GetTagData(MCPA_SessionCalls, 3, tags);
    callbytes = GetTagData(MCPA_CallBytes, 1024, tags);
    naccounts = (int)GetTagData(MCPA_Accounts, 1, tags);
    if (why) *why = NULL;
    if (!(loopsize = mcp_loop_size(&prof))) { if (why) *why = "invalid profile"; return NULL; }
    if (max_tools < 1 || max_tools > 256 || nodes < 1 || nodes > 0xFFFF) { if (why) *why = "invalid tool counts"; return NULL; }
    if (port < 1 || port > 65535) { if (why) *why = "invalid port"; return NULL; }
    if (nsess < 0 || nsess > 64 || (nsess && (ncalls < 1 || ncalls > 64 || callbytes < 64 || callbytes > 0x100000 ||
                                              naccounts < 1 || naccounts > 64))) {
        if (why) *why = "invalid session counts";
        return NULL;
    }
    if (!nsess) ncalls = naccounts = 0, callbytes = 0;
    token = (const char *)GetTagData(MCPA_AuthToken, 0, tags);
    if (token && !mcp_http_token_ok(token)) {
        if (why) *why = "invalid token: 16 to 256 characters of letters, digits, -._~+/ (and = at the end)";
        return NULL;
    }
    if (token && !GetTagData(MCPA_TlsCert, 0, tags) && !GetTagData(MCPA_AuthPlain, FALSE, tags)) {
        if (why) *why = "a token is refused over plaintext: give the endpoint TLS (MCPA_TlsCert)";
        return NULL;
    }
    cert = (const char *)GetTagData(MCPA_TlsCert, 0, tags);
    key = (const char *)GetTagData(MCPA_TlsKey, 0, tags);
    certlen = keylen = tlssize = 0;
    tlsbase = NULL;
    if (cert) {
        certlen = strlen(cert) + 1;
        keylen = key ? strlen(key) + 1 : 0;
        if (!key || certlen > 16385 || keylen > 16385) { if (why) *why = "TLS: a certificate and a key, PEM, at most 16 KB each"; return NULL; }
        if (!(tlsbase = OpenLibrary(MCPTLS_NAME, 0))) { if (why) *why = "TLS asked for, and no mcptls.library"; return NULL; }
        if (!(tlssize = TlsSize(tlsbase, prof.conns, 0))) {
            CloseLibrary(tlsbase);
            if (why) *why = "TLS: invalid number of connections";
            return NULL;
        }
    }
    sesssize = ALIGN16((size_t)nsess * sizeof(struct mcp_sess)) + ALIGN16((size_t)nsess * sizeof(mcp_session *)) +
               ALIGN16((size_t)nsess * (size_t)ncalls * sizeof(mcp_pcall)) +
               ALIGN16((size_t)nsess * (size_t)ncalls * callbytes) + ALIGN16((size_t)naccounts * sizeof(mcp_account));

    size = ALIGN16(sizeof *e) + ALIGN16((size_t)max_tools * sizeof(mcp_tool)) +
           ALIGN16((size_t)max_tools * sizeof(mcp_tool *)) + ALIGN16((size_t)nodes * sizeof(mcp_node)) + sesssize + loopsize +
           ALIGN16(tlssize) + ALIGN16(certlen) + ALIGN16(keylen);
    if (!(m = AllocVec(size, MEMF_ANY | MEMF_CLEAR))) {
        if (tlsbase) CloseLibrary(tlsbase);
        if (why) *why = "no memory for the endpoint";
        return NULL;
    }
    e = (mcp_ep *)m;                m += ALIGN16(sizeof *e);
    e->tools = (mcp_tool *)m;       m += ALIGN16((size_t)max_tools * sizeof(mcp_tool));
    e->table = (mcp_tool **)m;      m += ALIGN16((size_t)max_tools * sizeof(mcp_tool *));
    e->snodes = (mcp_node *)m;      m += ALIGN16((size_t)nodes * sizeof(mcp_node));
    if (nsess) {
        mcp_pcall *calls;
        char *bufs;
        size_t total, block = (size_t)ncalls * callbytes;
        int i, k;
        e->sess = (struct mcp_sess *)m;  m += ALIGN16((size_t)nsess * sizeof(struct mcp_sess));
        e->stable = (mcp_session **)m;   m += ALIGN16((size_t)nsess * sizeof(mcp_session *));
        calls = (mcp_pcall *)m;          m += ALIGN16((size_t)nsess * (size_t)ncalls * sizeof(mcp_pcall));
        bufs = m;                        m += ALIGN16((size_t)nsess * (size_t)ncalls * callbytes);
        e->accounts = (mcp_account *)m;  m += ALIGN16((size_t)naccounts * sizeof(mcp_account));
        total = GetTagData(MCPA_LedgerTotal, (ULONG)nsess * block, tags);
        e->ledger.total = total;
        e->ledger.max_quarantined = GetTagData(MCPA_LedgerQuarantine, total, tags);
        e->ledger.accounts = e->accounts;
        e->ledger.count = naccounts;
        for (i = 0; i < naccounts; i++) {
            e->accounts[i].max = GetTagData(MCPA_AccountMax, total, tags);
            e->accounts[i].reserved = GetTagData(MCPA_AccountReserve, 0, tags);
            e->accounts[i].max_quarantined = GetTagData(MCPA_AccountQuarantine, e->accounts[i].max, tags);
        }
        e->max_quarantine = (int)GetTagData(MCPA_MaxQuarantine, 2, tags);
        e->max_failures = (int)GetTagData(MCPA_MaxFailures, 3, tags);
        for (i = 0; i < nsess; i++) {
            struct mcp_sess *w = &e->sess[i];
            w->magic = SESS_MAGIC;
            w->ep = e;
            w->slot = i;
            w->s.calls = calls + (size_t)i * (size_t)ncalls;
            w->s.ncalls = ncalls;
            for (k = 0; k < ncalls; k++) {
                w->s.calls[k].buf = bufs + ((size_t)i * (size_t)ncalls + (size_t)k) * callbytes;
                w->s.calls[k].cap = callbytes;
            }
            w->s.ledger = &e->ledger;
            w->s.block = block;
            e->stable[i] = &w->s;
        }
    }
    e->nsess = nsess;
    e->ncalls = ncalls;
    e->callbytes = callbytes;
    InitSemaphore(&e->opensem);
    e->loopmem = m;                 m += loopsize;
    if (tlsbase) {
        e->tlsbase = tlsbase;
        e->tlsmem = m;              m += ALIGN16(tlssize);
        e->tlssize = tlssize;
        e->cert = m;                m += ALIGN16(certlen);
        e->key = m;
        CopyMem((APTR)cert, e->cert, certlen);
        CopyMem((APTR)key, e->key, keylen);
    }
    e->loopsize = loopsize;
    e->blocksize = size;
    e->base = b;
    e->prof = prof;
    e->max_tools = max_tools;
    e->snodes_cap = nodes;

    e->server.name = (const char *)GetTagData(MCPA_Name, (IPTR)"aros-mcp", tags);
    e->server.version = (const char *)GetTagData(MCPA_Version, (IPTR)"0.1", tags);
    e->server.instructions = (const char *)GetTagData(MCPA_Instructions, 0, tags);
    e->server.no_legacy = !GetTagData(MCPA_Legacy, TRUE, tags);
    e->server.tools = e->table;
    e->server.tool_cap = max_tools;

    if (token) {
        size_t n = 0;
        while (token[n]) { e->token[n] = token[n]; n++; }
        e->token[n] = 0;
        e->cfg.http.bearer = e->token;
        e->cfg.auth_plain = GetTagData(MCPA_AuthPlain, FALSE, tags) != 0;
    }
    e->cfg.ip = GetTagData(MCPA_Address, 0x7F000001, tags);
    e->cfg.port = (uint16_t)port;
    e->cfg.http.path = "/mcp";
    hostport(e->hostbuf[0], sizeof e->hostbuf[0], "127.0.0.1", port);
    hostport(e->hostbuf[1], sizeof e->hostbuf[1], "localhost", port);
    e->hosts[0] = e->hostbuf[0];
    e->hosts[1] = e->hostbuf[1];
    if ((host = (const char *)GetTagData(MCPA_HostName, 0, tags)) != NULL) {
        hostport(e->hostbuf[2], sizeof e->hostbuf[2], host, port);
        e->hosts[2] = e->hostbuf[2];
    }
    e->cfg.http.hosts = e->hosts;
    e->cfg.read_ms = (long)GetTagData(MCPA_ReadMs, 10000, tags);
    e->cfg.run_ms = (long)GetTagData(MCPA_RunMs, 30000, tags);
    e->cfg.write_ms = (long)GetTagData(MCPA_WriteMs, 10000, tags);
    e->cfg.rate = (int)GetTagData(MCPA_Rate, 50, tags);
    e->cfg.burst = (int)GetTagData(MCPA_Burst, 100, tags);
    e->pub.name = (const char *)GetTagData(MCPA_Publish, 0, tags);
    e->pub.port = (int)port;
    e->pub.hosts = &e->hosts[e->hosts[2] ? 3 : 2];  /* from the first free slot: the list ends at a NULL */
    e->pub.slots = 5;
    e->pub.plain = (int)GetTagData(MCPA_PublishPlain, FALSE, tags);
    e->pub.tls = tlsbase != NULL;
    e->cfg.handshake_ms = (long)GetTagData(MCPA_HandshakeMs, 10000, tags);
    e->state = MCPS_CREATED;

    e->creator = GetETaskID(FindTask(NULL));
    Forbid();
    AddTail((struct List *)&b->b_eps, (struct Node *)&e->node);
    b->b_holds++;
    b->b_endpoints++;
    Permit();
    return e;
}

const char *ep_add_tool(mcp_ep *e, struct TagItem *tags)
{
    mcp_tool *t;
    int n = (int)GetTagData(MCPT_SchemaNodes, DEF_NODES, tags);
    const char *why;
    if (e->state != MCPS_CREATED) return "tools are added before the first start";
    if (e->server.tool_count >= e->max_tools) return "no room for another tool (MCPA_MaxTools)";
    if (n < 1 || n > e->snodes_cap - e->snodes_used) return "no room for the schema (MCPA_SchemaNodes)";
    t = &e->tools[e->server.tool_count];
    memset(t, 0, sizeof *t);
    t->name = (const char *)GetTagData(MCPT_Name, 0, tags);
    t->title = (const char *)GetTagData(MCPT_Title, 0, tags);
    t->description = (const char *)GetTagData(MCPT_Description, 0, tags);
    t->input_schema = (const char *)GetTagData(MCPT_Schema, (IPTR)"{\"type\":\"object\"}", tags);
    t->read_only = (int)GetTagData(MCPT_ReadOnly, TRUE, tags);
    t->destructive = (int)GetTagData(MCPT_Destructive, FALSE, tags);
    t->exposed = (int)GetTagData(MCPT_Exposed, FALSE, tags);
    t->fn = (mcp_tool_fn)GetTagData(MCPT_Function, 0, tags);
    t->user = (void *)GetTagData(MCPT_UserData, 0, tags);
    t->schema_nodes = e->snodes + e->snodes_used;
    t->schema_cap = n;
    if (!t->name || !t->fn) return "a tool needs a name and a function";
    if ((why = mcp_server_add_tool(&e->server, t)) != NULL) return why;
    e->snodes_used += n;
    return NULL;
}

static void nothing(void *v) { (void)v; }

/* The provider's wake-up: the library signals its task, it does not call its code. */
static void sess_wake(void *v)
{
    struct mcp_sess *w = v;
    Forbid();
    if (w->task) Signal(w->task, w->mask);
    Permit();
}

static int assign(void *ctx, const mcp_session *s, const void *evidence)
{
    (void)s; (void)evidence;
    return ((mcp_ep *)ctx)->pending_account;
}

static int any_pinned(mcp_ep *e)
{
    int i;
    for (i = 0; e->hosted && i < e->nsess; i++)
        if (mcp_prov_pinned(&e->sess[i].s)) return 1;
    return 0;
}

/* In the endpoint's process before every wait (L5): what the task-gone hook marked. */
static long ep_tick(void *v)
{
    mcp_ep *e = v;
    long wait = -1;
    int i;
    if (e->pub.msgport) wait = mcp_publish_tick(&e->pub);
    if (e->orphaned) plat_stop(&e->net);
    for (i = 0; i < e->nsess; i++)
        if (e->sess[i].dead) {
            e->sess[i].dead = 0;
            mcp_prov_gone(&e->sess[i].s, 0);        /* gone, not proven ended */
        }
    return wait;
}

static void ready(void *v)
{
    mcp_ep *e = v;
    if (e->pub.name) {              /* published once the port listens, from this process */
        e->pub.session = e->pub.op = e->pub.msgport = NULL;
        mcp_publish_start(&e->pub, &e->net);
        plat_set_tick(&e->net, mcp_publish_mask(&e->pub), ep_tick, e);
    }
    e->state = MCPS_RUNNING;
    tell(e);
}

/* The endpoint's process. */
static void ep_entry(void)
{
    mcp_ep *e = FindTask(NULL)->tc_UserData;
    int rc = -1;
    if (plat_init(&e->net)) {
        plat_set_tick(&e->net, 0, ep_tick, e);
        rc = mcp_loop_run(e->loop, &e->net, ready, e);
        /* Sessions outlive the loop: a provider that closes later must not signal this
         * process, which is about to go, nor workers that are gone. */
        if (e->pub.name) mcp_publish_stop(&e->pub);    /* withdrawn before the process goes */
        if (e->hosted) {
            mcp_pool *p = &e->loop->pool;
            p->ops.lock(p->ops.ctx);
            p->ops.wake_owner = nothing;
            p->ops.wake_workers = nothing;
            p->ops.unlock(p->ops.ctx);
        }
        plat_done(&e->net);
    } else
        e->why = "no bsdsocket.library, signals or timer in the endpoint's process";
    if (rc == -1 && !e->why) e->why = "cannot listen or start the workers";
    if (e->tls) {                   /* this run's TLS instance: freed here, not under Forbid() */
        struct Library *TLSBase = e->tlsbase;
        e->tlscounts[0] = e->loop->n_handshakes;
        e->tlscounts[1] = e->loop->n_handshake_failed;
        e->tlscounts[2] = e->loop->n_handshake_refused;
        e->tlspeak = TlsQuery(TLSBase, e->tls, MCPTLS_Q_PEAK);
        TlsFree(TLSBase, e->tls);
        e->tls = NULL;
    }
    e->counts[0] = e->loop->n_accepted;
    e->counts[1] = e->loop->n_done;
    e->counts[2] = e->loop->n_cancelled;
    e->counts[3] = e->loop->n_timeout;
    e->counts[4] = e->loop->n_refused;
    e->counts[5] = e->loop->n_gone;
    e->eras[0] = e->loop->n_modern;
    e->eras[1] = e->loop->n_legacy;
    e->eras[2] = e->loop->n_version;
    e->auth_refused = e->loop->n_auth_refused;
    Forbid();                       /* until the process is gone: then nobody is in this code */
    e->result = rc;
    e->state = MCPS_STOPPED;
    if (e->waiter) Signal(e->waiter, e->waitmask);
}

/* Waits, in the caller's task, until the state is no longer s. */
static void wait_change(mcp_ep *e, int s)
{
    BYTE sig = AllocSignal(-1);
    ULONG mask = sig >= 0 ? 1UL << sig : SIGF_SINGLE;
    if (sig < 0) SetSignal(0, SIGF_SINGLE);
    Forbid();
    e->waitmask = mask;
    e->waiter = FindTask(NULL);
    while (e->state == s) Wait(mask);    /* Wait() breaks the Forbid() while it sleeps */
    e->waiter = NULL;
    Permit();
    if (sig >= 0) FreeSignal(sig);
}

/* A run that did not start: its TLS instance goes at once. */
static void drop_tls(mcp_ep *e)
{
    if (e->tls) TlsFree(e->tlsbase, e->tls);
    e->tls = NULL;
    e->cfg.tls = NULL;
}

const char *ep_start(mcp_ep *e)
{
    const char *why;
    struct TagItem tags[] = {
        { NP_Entry, (IPTR)ep_entry },
        { NP_Name, (IPTR)"mcp endpoint" },
        { NP_StackSize, e->tlsbase ? 65536 : 16384 },  /* mbedTLS's handshake runs on this stack */
        { NP_UserData, (IPTR)e },
        { NP_Input, (IPTR)BNULL }, { NP_Output, (IPTR)BNULL }, { NP_CloseInput, FALSE }, { NP_CloseOutput, FALSE },
        { TAG_DONE, 0 }
    };
    if (e->state == MCPS_RUNNING) return "already running";
    if (any_pinned(e)) return "a provider session of the last run is still in use";
    if (e->nsess) {                 /* the directory must be in the server before the loop copies it */
        e->server.dir = NULL;
        e->hosted = 0;
    }
    e->cfg.tls = NULL;
    if (e->tlsbase) {               /* this run's instance, in the caller's task */
        APTR t = NULL;
        if ((why = (const char *)TlsInit(e->tlsbase, e->tlsmem, e->tlssize, e->prof.conns, 0, e->cert, e->key, &t)) != NULL)
            return why;
        e->tls = t;
        e->cfg.tls = (const mcp_transport *)TlsTransport(e->tlsbase, t);
    }
    if ((why = mcp_loop_init(e->loopmem, e->loopsize, &e->prof, &e->cfg, &e->server, &e->loop)) != NULL) {
        drop_tls(e);
        return why;
    }
    if (e->nsess) {
        mcp_host_init(&e->host, &e->server, e->stable, e->nsess, &e->loop->pool);
        e->host.page = e->prof.out - MCP_LIST_HEAD;
        e->host.assign = assign;
        e->host.assign_ctx = e;
        e->hosted = 1;
    }
    e->why = NULL;
    e->state = MCPS_CREATED + 1;    /* starting */
    Forbid();
    if (!CreateNewProc(tags)) {
        e->state = MCPS_STOPPED;
        Permit();
        drop_tls(e);
        return "cannot create the endpoint's process";
    }
    Permit();
    wait_change(e, MCPS_CREATED + 1);
    return e->state == MCPS_RUNNING ? NULL : e->why ? e->why : "did not start";
}

LONG ep_stop(mcp_ep *e)
{
    if (e->state == MCPS_RUNNING) {
        plat_stop(&e->net);
        wait_change(e, MCPS_RUNNING);
    }
    return e->result;
}

LONG ep_dispose(mcp_ep *e)
{
    struct McpBase *b;
    if (!e) return 1;
    if (e->state != MCPS_CREATED && e->state != MCPS_STOPPED) return 0;
    if (any_pinned(e) || (e->hosted && !mcp_host_done(&e->host))) return 0;
    b = e->base;
    Forbid();
    Remove((struct Node *)&e->node);
    b->b_holds--;
    Permit();
    if (e->tlsbase) CloseLibrary(e->tlsbase);
    wipe(e->token, sizeof e->token);
    FreeVec(e);
    return 1;
}

IPTR ep_query(mcp_ep *e, ULONG what)
{
    switch (what) {
    case MCPE_STATE: return (IPTR)e->state;
    case MCPE_ACCEPTED: case MCPE_DONE: case MCPE_CANCELLED: case MCPE_TIMEOUT: case MCPE_REFUSED: case MCPE_GONE:
        if (e->state == MCPS_RUNNING) {
            mcp_loop *l = e->loop;
            unsigned long c[6] = { l->n_accepted, l->n_done, l->n_cancelled, l->n_timeout, l->n_refused, l->n_gone };
            return c[what - MCPE_ACCEPTED];
        }
        return e->counts[what - MCPE_ACCEPTED];
    case MCPE_MODERN: case MCPE_LEGACY: case MCPE_VERSION_REFUSED:
        if (e->state == MCPS_RUNNING) {
            mcp_loop *l = e->loop;
            unsigned long c[3] = { l->n_modern, l->n_legacy, l->n_version };
            return c[what - MCPE_MODERN];
        }
        return e->eras[what - MCPE_MODERN];
    case MCPE_AUTH_REFUSED:
        return e->state == MCPS_RUNNING ? (IPTR)((mcp_loop *)e->loop)->n_auth_refused : (IPTR)e->auth_refused;
    case MCPE_BLOCK: return e->blocksize;
    case MCPE_RESULT: return (IPTR)(LONG)e->result;
    case MCPE_SESSIONS: return (IPTR)e->nsess;
    case MCPE_PUBLISHED: return (IPTR)e->pub.registered;
    case MCPE_PLAIN_REFUSED: return (IPTR)e->pub.plain_refused;
    case MCPE_TLS: return (IPTR)(e->tlsbase != NULL);
    case MCPE_TLS_HANDSHAKES: case MCPE_TLS_FAILED: case MCPE_TLS_REFUSED:
        if (e->state == MCPS_RUNNING && e->tls) {
            mcp_loop *l = e->loop;
            unsigned long c[3] = { l->n_handshakes, l->n_handshake_failed, l->n_handshake_refused };
            return c[what - MCPE_TLS_HANDSHAKES];
        }
        return e->tlscounts[what - MCPE_TLS_HANDSHAKES];
    case MCPE_TLS_PEAK:
        if (e->state == MCPS_RUNNING && e->tls) return TlsQuery(e->tlsbase, e->tls, MCPTLS_Q_PEAK);
        return (IPTR)e->tlspeak;
    case MCPE_TLS_RESERVED: return (IPTR)e->tlssize;
    case MCPE_PUBLISH_LOST: return (IPTR)e->pub.lost;
    case MCPE_REGISTRATIONS: return (IPTR)e->pub.registrations;
    case MCPE_HOST_REFUSED: return (IPTR)e->pub.refused;
    case MCPE_FOLLOWS: return (IPTR)e->pub.follows;
    case MCPE_FOLLOWS_OPEN: return (IPTR)(e->pub.follows - e->pub.follows_ended);
    }
    return (IPTR)-1;
}

/* ---- Provider sessions (L3) ------------------------------------------------------------ */


static struct mcp_sess *of(mcp_session *s)
{
    struct mcp_sess *w;
    if (!s) return NULL;
    w = (struct mcp_sess *)((char *)s - offsetof(struct mcp_sess, s));
    return w->magic == SESS_MAGIC ? w : NULL;
}

void *ep_session_open(mcp_ep *e, struct TagItem *tags)
{
    const char **why = (const char **)GetTagData(MCPS_Error, 0, tags);
    const char *r = NULL;
    struct mcp_sess *w = NULL;
    LONG slot = (LONG)GetTagData(MCPS_Slot, (ULONG)-1, tags);
    int i;
    if (why) *why = NULL;
    if (!e->nsess) r = "the endpoint has no provider sessions (MCPA_Sessions)";
    else if (e->state != MCPS_RUNNING) r = "the endpoint is not running";
    else if (slot >= e->nsess || slot < -1) r = "no such session slot";
    if (r) { if (why) *why = r; return NULL; }
    ObtainSemaphore(&e->opensem);
    if (slot >= 0) w = &e->sess[slot];
    else
        for (i = 0; i < e->nsess && !w; i++)
            if (!mcp_prov_pinned(&e->sess[i].s)) w = &e->sess[i];
    if (!w) r = "every session slot is in use";
    else if (mcp_prov_pinned(&w->s)) r = "the former session still holds the block";
    else {
        Forbid();
        w->task = NULL;
        Permit();
        w->s.name = (const char *)GetTagData(MCPS_Name, (IPTR)"provider", tags);
        w->s.tools = (mcp_tool *)GetTagData(MCPS_Tools, 0, tags);
        w->s.ntools = (int)GetTagData(MCPS_ToolCount, 0, tags);
        w->s.wake = sess_wake;
        w->s.wake_ctx = w;
        w->s.max_quarantine = e->max_quarantine;
        w->s.max_failures = e->max_failures;
        e->pending_account = (int)GetTagData(MCPS_Account, 0, tags);
        r = w->s.tools ? mcp_host_open(&e->host, &w->s, NULL) : "no tools";
    }
    ReleaseSemaphore(&e->opensem);
    if (r) { if (why) *why = r; return NULL; }
    return &w->s;                   /* one handle for the endpoint's side and the provider's */
}

static int locked(struct mcp_sess *w)
{
    mcp_pool *p = &w->ep->loop->pool;
    p->ops.lock(p->ops.ctx);
    return 1;
}
static void unlocked(struct mcp_sess *w) { mcp_pool *p = &w->ep->loop->pool; p->ops.unlock(p->ops.ctx); }

void ep_session_gone(void *h, LONG ended)
{
    struct mcp_sess *w = of(h);
    if (!w || !w->ep->hosted) return;
    if (ended) { Forbid(); w->task = NULL; w->task_id = 0; Permit(); }
    mcp_prov_gone(&w->s, ended != 0);
}

IPTR ep_session_query(void *h, ULONG what)
{
    struct mcp_sess *w = of(h);
    IPTR r = (IPTR)-1;
    if (!w) return r;
    if (what == MCPX_SLOT) return (IPTR)w->slot;
    if (!w->ep->hosted) return what == MCPX_PINNED || what == MCPX_STATE || what == MCPX_LENT || what == MCPX_QUARANTINED ? 0 : r;
    if (what == MCPX_PINNED) return (IPTR)mcp_prov_pinned(&w->s);
    locked(w);
    switch (what) {
    case MCPX_STATE: r = w->s.state; break;
    case MCPX_LENT: r = (IPTR)w->s.lent; break;
    case MCPX_QUARANTINED: r = (IPTR)w->s.quarantined; break;
    }
    unlocked(w);
    return r;
}

LONG ep_session_gen(void *h, uint64_t *out)
{
    struct mcp_sess *w = of(h);
    if (!w || !w->ep->hosted) return 0;
    locked(w);
    *out = w->s.gen;
    unlocked(w);
    return 1;
}

/* The provider's side. A handle that is not a session, or a session of a run whose loop
 * is gone and never hosted, is refused as "over". */
mcp_pcall *prov_take(mcp_session *s, const uint64_t *gen)
{
    struct mcp_sess *w = of(s);
    return w && w->ep->hosted ? mcp_prov_take(s, *gen) : NULL;
}

LONG prov_answer(mcp_pcall *c, const uint64_t *serial, ULONG len, LONG err)
{
    struct mcp_sess *w = c ? of(c->s) : NULL;
    return w && w->ep->hosted ? mcp_prov_answer(c, *serial, len, err != 0) : 0;
}

LONG prov_close(mcp_session *s, const uint64_t *gen)
{
    struct mcp_sess *w = of(s);
    int done;
    if (!w || !w->ep->hosted) return 1;
    done = mcp_prov_close(s, *gen);
    if (done) {
        Forbid();
        if (w->s.gen == *gen) { w->task = NULL; w->task_id = 0; }
        Permit();
    }
    return done;
}

LONG prov_over(mcp_session *s, const uint64_t *gen)
{
    struct mcp_sess *w = of(s);
    return !w || !w->ep->hosted || mcp_prov_over(s, *gen);
}

LONG prov_wanted(mcp_pcall *c, const uint64_t *serial)
{
    struct mcp_sess *w = c ? of(c->s) : NULL;
    return w && w->ep->hosted ? mcp_prov_wanted(c, *serial) : 0;
}

void prov_signal(mcp_session *s, const uint64_t *gen)
{
    struct mcp_sess *w = of(s);
    if (w && w->ep->hosted) mcp_prov_signal(s, *gen);
}

LONG prov_set_wake(mcp_session *s, const uint64_t *gen, struct Task *task, ULONG mask)
{
    struct mcp_sess *w = of(s);
    int ok;
    if (!w || !w->ep->hosted) return 0;
    locked(w);
    ok = w->s.gen == *gen && (w->s.state == MCP_P_OPEN || w->s.state == MCP_P_CLOSING);
    unlocked(w);
    if (!ok) return 0;
    Forbid();
    w->task = task;
    w->mask = mask;
    w->task_id = task ? GetETaskID(task) : 0;
    Permit();
    return 1;
}

/* ---- L5: what the library's task-gone hook and expunge ask of an endpoint (under Forbid) ---- */

void ep_task_gone(mcp_ep *e, ULONG id)
{
    int i, wake = 0;
    if (e->creator == id && !e->orphaned) { e->orphaned = 1; wake = 1; }
    for (i = 0; i < e->nsess; i++)
        if (e->sess[i].task_id == id) {
            e->sess[i].task = NULL;                 /* nobody signals a dead task */
            e->sess[i].task_id = 0;
            e->sess[i].dead = 1;
            wake = 1;
        }
    /* RUNNING under Forbid(): the process exists (it leaves under Forbid() after STOPPED). */
    if (wake && e->state == MCPS_RUNNING) Signal(e->net.owner, e->net.wake_mask);
}

int ep_orphaned(mcp_ep *e) { return e->orphaned; }

/* The plat's semaphore is the pool's lock; it exists once the endpoint has been started. */
static int pinned_locked(mcp_ep *e)
{
    int i;
    for (i = 0; i < e->nsess; i++)
        if (e->sess[i].s.charged || e->sess[i].s.unproven) return 1;
    return 0;
}

int ep_pinned(mcp_ep *e)
{
    int p;
    if (!e->hosted || (e->state != MCPS_RUNNING && e->state != MCPS_STOPPED)) return 0;
    if (!AttemptSemaphore(&e->net.sem)) return 1;   /* in use this very moment: say so */
    p = pinned_locked(e);
    ReleaseSemaphore(&e->net.sem);
    return p;
}

/* Orphaned, its process gone (STOPPED seen under Forbid()), nothing pinned, the directory free. */
int ep_reclaimable(mcp_ep *e)
{
    int ok;
    if (!e->orphaned || (e->state != MCPS_CREATED && e->state != MCPS_STOPPED)) return 0;
    if (!e->hosted) return 1;
    if (!AttemptSemaphore(&e->net.sem)) return 0;
    ok = !pinned_locked(e) && mcp_host_done(&e->host);
    ReleaseSemaphore(&e->net.sem);
    return ok;
}

/* Under Forbid() (L5): stopped, so its TLS instance was already freed by its process. */
void ep_free(mcp_ep *e)
{
    if (e->tlsbase) CloseLibrary(e->tlsbase);
    wipe(e->token, sizeof e->token);
    FreeVec(e);
}
