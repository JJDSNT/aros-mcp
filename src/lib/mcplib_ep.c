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
 *   The process leaves under Forbid(), so the library's code stays until it is gone. */
#include "mcplib_int.h"
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>

#define ALIGN16(n) (((n) + 15) & ~(size_t)15)
#define DEF_TOOLS 4
#define DEF_NODES 32

struct mcp_ep {
    struct McpBase *base;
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
    const char *hosts[4];
    char hostbuf[3][80];
    struct Task *volatile waiter;   /* told when the state changes */
    volatile ULONG waitmask;
    volatile int state, result;
    const char *why;
    unsigned long counts[6];        /* of the last run */
};

/* Text without the C library: s, then a decimal port. */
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
    int max_tools, nodes;
    size_t loopsize, size;
    char *m;
    const char *host;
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
    if (why) *why = NULL;
    if (!(loopsize = mcp_loop_size(&prof))) { if (why) *why = "invalid profile"; return NULL; }
    if (max_tools < 1 || max_tools > 256 || nodes < 1 || nodes > 0xFFFF) { if (why) *why = "invalid tool counts"; return NULL; }
    if (port < 1 || port > 65535) { if (why) *why = "invalid port"; return NULL; }

    size = ALIGN16(sizeof *e) + ALIGN16((size_t)max_tools * sizeof(mcp_tool)) +
           ALIGN16((size_t)max_tools * sizeof(mcp_tool *)) + ALIGN16((size_t)nodes * sizeof(mcp_node)) + loopsize;
    if (!(m = AllocVec(size, MEMF_ANY | MEMF_CLEAR))) { if (why) *why = "no memory for the endpoint"; return NULL; }
    e = (mcp_ep *)m;                m += ALIGN16(sizeof *e);
    e->tools = (mcp_tool *)m;       m += ALIGN16((size_t)max_tools * sizeof(mcp_tool));
    e->table = (mcp_tool **)m;      m += ALIGN16((size_t)max_tools * sizeof(mcp_tool *));
    e->snodes = (mcp_node *)m;      m += ALIGN16((size_t)nodes * sizeof(mcp_node));
    e->loopmem = m;
    e->loopsize = loopsize;
    e->blocksize = size;
    e->base = b;
    e->prof = prof;
    e->max_tools = max_tools;
    e->snodes_cap = nodes;

    e->server.name = (const char *)GetTagData(MCPA_Name, (IPTR)"aros-mcp", tags);
    e->server.version = (const char *)GetTagData(MCPA_Version, (IPTR)"0.1", tags);
    e->server.instructions = (const char *)GetTagData(MCPA_Instructions, 0, tags);
    e->server.tools = e->table;
    e->server.tool_cap = max_tools;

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
    e->state = MCPS_CREATED;

    Forbid();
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

static void ready(void *v)
{
    mcp_ep *e = v;
    e->state = MCPS_RUNNING;
    tell(e);
}

/* The endpoint's process. */
static void ep_entry(void)
{
    mcp_ep *e = FindTask(NULL)->tc_UserData;
    int rc = -1;
    if (plat_init(&e->net)) {
        rc = mcp_loop_run(e->loop, &e->net, ready, e);
        plat_done(&e->net);
    } else
        e->why = "no bsdsocket.library, signals or timer in the endpoint's process";
    if (rc == -1 && !e->why) e->why = "cannot listen or start the workers";
    e->counts[0] = e->loop->n_accepted;
    e->counts[1] = e->loop->n_done;
    e->counts[2] = e->loop->n_cancelled;
    e->counts[3] = e->loop->n_timeout;
    e->counts[4] = e->loop->n_refused;
    e->counts[5] = e->loop->n_gone;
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

const char *ep_start(mcp_ep *e)
{
    const char *why;
    struct TagItem tags[] = {
        { NP_Entry, (IPTR)ep_entry },
        { NP_Name, (IPTR)"mcp endpoint" },
        { NP_StackSize, 16384 },
        { NP_UserData, (IPTR)e },
        { NP_Input, (IPTR)BNULL }, { NP_Output, (IPTR)BNULL }, { NP_CloseInput, FALSE }, { NP_CloseOutput, FALSE },
        { TAG_DONE, 0 }
    };
    if (e->state == MCPS_RUNNING) return "already running";
    if ((why = mcp_loop_init(e->loopmem, e->loopsize, &e->prof, &e->cfg, &e->server, &e->loop)) != NULL) return why;
    e->why = NULL;
    e->state = MCPS_CREATED + 1;    /* starting */
    Forbid();
    if (!CreateNewProc(tags)) {
        e->state = MCPS_STOPPED;
        Permit();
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
    b = e->base;
    FreeVec(e);
    Forbid();
    b->b_holds--;
    Permit();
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
    case MCPE_BLOCK: return e->blocksize;
    case MCPE_RESULT: return (IPTR)(LONG)e->result;
    }
    return (IPTR)-1;
}
