/* Native owner for the existing hub state machine, with a bounded completion
 * mailbox. Consumer vectors serialize directory access. Only the library
 * process drives service, deadlines and pool shutdown. */
#include "mcplib_int.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#define __KERNEL_NOLIBBASE__
#include <proto/kernel.h>
#include <string.h>

#define MANAGED_MAX 2
#define COORD_STACK 24576
#define MANAGED_MAGIC 0x4d434855UL

typedef struct {
    ULONG id, budget;
} managed_peer;

typedef struct {
    struct McpHubResult result;
    char *data;
    ULONG capacity;
    int request, ready;
} managed_result;

struct mcp_managed {
    struct MinNode link;
    struct McpBase *base;
    struct SignalSemaphore guard;
    struct Task *owner;
    ULONG owner_id, wake, magic, coordinator_id, next_id;
    int max, workers, closing, exited, broken;
    LONG status;
    ULONG result_budget, reserved;
    mcp_hub *hub;
    plat pool;
    managed_peer peers[MCP_HUB_MAX];
    managed_result results[MCP_HUB_REQS];
#ifdef MCP_TEST_HUB_STACK
    ULONG sampled_worker, sampled_coordinator;
#endif
};

#ifdef MCP_TEST_HUB_STACK
/* Test builds on downward-growing native stacks. Keep the bottom guard and
 * 512 bytes below the active frame intact. Sample the deepest overwritten
 * byte in the painted region, with the unpainted frame margin included. */
struct stack_sample { uintptr_t first, last, top; };

static struct stack_sample paint(void *frame)
{
    struct Task *task = FindTask(NULL);
    struct stack_sample s = { (uintptr_t)task->tc_SPLower + 256,
                              (uintptr_t)frame - 512, (uintptr_t)task->tc_SPUpper };
    uintptr_t p;
    if (s.first >= s.last || s.last >= s.top || s.top - s.first > 131072) {
        s.first = s.last = s.top = 0;
        return s;
    }
    for (p = s.first; p < s.last; p++) *(volatile UBYTE *)p = 0xa5;
    return s;
}

static ULONG sampled(const struct stack_sample *s)
{
    uintptr_t p;
    for (p = s->first; p < s->last && *(volatile UBYTE *)p == 0xa5; p++) ;
    return (ULONG)(s->top - p);
}
#endif

static void notify(mcp_managed *m)
{
    Forbid();
    if (m->owner) Signal(m->owner, m->wake);
    Permit();
}

static void kick(mcp_managed *m)
{
    Forbid();
    if (m->pool.owner && m->pool.wake_mask) Signal(m->pool.owner, m->pool.wake_mask);
    Permit();
}

static int owns(mcp_managed *m)
{
    return m && m->magic == MANAGED_MAGIC && m->owner == FindTask(NULL);
}

static int peer_slot(mcp_managed *m, ULONG id)
{
    int i;
    for (i = 0; id && i < m->max; i++)
        if (m->peers[i].id == id) return i;
    return -1;
}

static void event(void *ctx, const mcp_hub_event *e)
{
    mcp_managed *m = ctx;
    ObtainSemaphore(&m->guard);     /* recursive during service; stop runs outside the guard */
    if (e->kind == MCP_HUB_EV_DONE) {
        managed_result *r = e->user;   /* reserved before admission and held through take */
        r->result.generation = e->gen;
        r->result.outcome = e->outcome;
        r->result.effect = e->effect;
        r->result.kind = e->kind_of;
        if (e->len <= r->capacity) {
            r->result.length = (ULONG)e->len;
            if (e->len) memcpy(r->data, e->answer, e->len);
        } else {
            r->result.outcome = MCPR_LIMIT;
            r->result.kind = 0;
        }
        r->ready = 1;
    } else if (e->kind == MCP_HUB_EV_REMOVED) m->peers[e->server].id = 0;
    notify(m);
    ReleaseSemaphore(&m->guard);
}

static void coordinator(void)
{
    struct Task *self = FindTask(NULL);
    mcp_managed *m = self->tc_UserData;
    const char *why = "no clock or worker signals";
    int local;
#ifdef MCP_TEST_HUB_STACK
    struct stack_sample probe = paint(&probe);
#endif
    ObtainSemaphore(&m->guard);
    m->coordinator_id = GetETaskID(self);
    ReleaseSemaphore(&m->guard);
    local = plat_init_local(&m->pool);
    if (local)
        why = mcp_hub_init(m + 1, mcp_hub_size(), &m->pool, m->max, m->workers, event, m, &m->hub);
    ObtainSemaphore(&m->guard);
    m->status = why ? -1 : 1;
    notify(m);
    while (!why && !m->closing && m->owner && !m->broken) {
        fd_set r, w;
        long delay = mcp_hub_service(m->hub);
#ifdef MCP_TEST_HUB_STACK
        m->sampled_coordinator = sampled(&probe);
#endif
        ReleaseSemaphore(&m->guard);
        FD_ZERO(&r); FD_ZERO(&w);
        plat_select(&m->pool, 0, &r, &w, delay);
        ObtainSemaphore(&m->guard);
    }
    m->closing = 1;
    ReleaseSemaphore(&m->guard);
    if (m->broken) return;         /* an externally removed worker may still own an IO loan */
    if (!why) mcp_hub_stop(m->hub);
    Forbid();
    m->pool.owner = NULL;
    Permit();
    if (local) plat_done(&m->pool);

    ObtainSemaphore(&m->guard);
    Forbid();                     /* last access; DOS completes the process exit */
    m->hub = NULL;
    m->coordinator_id = 0;
    m->exited = 1;
    notify(m);
    ReleaseSemaphore(&m->guard);
}

mcp_managed *managed_create(struct McpBase *b, struct TagItem *tags)
{
    ULONG wake = (ULONG)GetTagData(MCPH_Wake, 0, tags);
    ULONG max = (ULONG)GetTagData(MCPH_Servers, MCP_HUB_DEFAULT, tags);
    ULONG workers = (ULONG)GetTagData(MCPH_Workers, 2, tags);
    ULONG budget = (ULONG)GetTagData(MCPH_ResultBudget, 262144, tags);
    struct Task *self = FindTask(NULL);
    APTR KernelBase = OpenResource("kernel.resource");
    mcp_managed *m;
    struct TagItem process[] = {
        { NP_Entry, (IPTR)coordinator }, { NP_Name, (IPTR)"mcp managed client" },
        { NP_StackSize, COORD_STACK }, { NP_UserData, 0 }, { TAG_DONE, 0 }
    };
    if (!KernelBase || KrnGetCPUCount() != 1 || !b->b_hooked || !GetETaskID(self) ||
        !wake || (wake & (wake - 1)) || !(self->tc_SigAlloc & wake) ||
        !max || max > MCP_HUB_MAX || workers < 2 || workers > PLAT_MAX_WORKERS ||
        !budget || budget > MCP_HUB_REQS * MCP_HUB_ANSWER_MAX)
        return NULL;
    if (!(m = AllocVec(sizeof *m + mcp_hub_size(), MEMF_ANY | MEMF_CLEAR))) return NULL;
    m->base = b;
    m->owner = self;
    m->owner_id = GetETaskID(self);
    m->wake = wake;
    m->max = (int)max;
    m->workers = (int)workers;
    m->result_budget = budget;
    m->magic = MANAGED_MAGIC;
    InitSemaphore(&m->guard);
    Forbid();
    if (b->b_nmanaged >= MANAGED_MAX) {
        Permit();
        FreeVec(m);
        return NULL;
    }
    b->b_nmanaged++;
    b->b_holds++;
    AddTail((struct List *)&b->b_managed, (struct Node *)&m->link);
    Permit();
    process[3].ti_Data = (IPTR)m;
    if (CreateNewProc(process)) return m;
    m->exited = 1;
    managed_close(m);
    return NULL;
}

static int active(mcp_managed *m)
{
    return m->status == 1 && !m->closing && !m->broken;
}

LONG managed_add(mcp_managed *m, const mcp_hub_server *s, const char **why)
{
    int slot;
    LONG id = -1;
    const char *ignored;
    if (!why) why = &ignored;
    *why = "invalid managed client";
    if (!owns(m) || !s || m->broken) return -1;
    ObtainSemaphore(&m->guard);
    if (!active(m)) *why = "managed client is not ready";
    else if (s->host && strlen(s->host) >= MCP_HTTP_HOST_BYTES) *why = "Host exceeds the native HTTP bound";
    else if (s->callers >= m->workers) *why = "one worker must remain available to other peers";
    else if (s->timeout_ms < 0 || s->timeout_ms > MCP_ASYNC_TIMEOUT_MAX) *why = "invalid timeout";
    else if (m->next_id >= 0x7fffffffUL) *why = "identity limit";
    else if ((slot = mcp_hub_add(m->hub, s, why)) >= 0) {
        m->peers[slot].id = ++m->next_id;
        m->peers[slot].budget = s->answer ? (ULONG)s->answer : MCP_HUB_ANSWER_DEFAULT;
        id = (LONG)m->next_id;
    }
    ReleaseSemaphore(&m->guard);
    return id;
}

LONG managed_peer_action(mcp_managed *m, ULONG id, ULONG action)
{
    int slot, rc = -1;
    if (!owns(m) || m->broken) return 0;
    ObtainSemaphore(&m->guard);
    if (active(m) && (slot = peer_slot(m, id)) >= 0) {
        switch (action) {
        case MCPH_Enable: rc = mcp_hub_enable(m->hub, slot, 1); break;
        case MCPH_Disable: rc = mcp_hub_enable(m->hub, slot, 0); break;
        case MCPH_Refresh: rc = mcp_hub_refresh(m->hub, slot); break;
        case MCPH_Remove: rc = mcp_hub_remove(m->hub, slot); break;
        }
    }
    ReleaseSemaphore(&m->guard);
    return rc == 0;
}

LONG managed_info(mcp_managed *m, ULONG id, struct McpHubInfo *info)
{
    LONG rc = -1;
    int slot;
    if (!owns(m) || !info || m->broken) return rc;
    ObtainSemaphore(&m->guard);
    memset(info, 0, sizeof *info);
    if (active(m)) {
        info->workers = (ULONG)m->workers;
#ifdef MCP_TEST_HUB_STACK
        info->sampled_worker = m->sampled_worker;
        info->sampled_coordinator = m->sampled_coordinator;
#endif
        info->stack_bytes = COORD_STACK + (ULONG)m->workers * MCP_HUB_WORKER_STACK;
        info->engine_bytes = (ULONG)(sizeof *m + mcp_hub_bytes(m->hub));
        if (!id || ((slot = peer_slot(m, id)) >= 0 && !mcp_hub_info_of(m->hub, slot, &info->peer))) rc = 1;
    } else if (!m->closing && !m->status && !id) rc = 0;
    info->held_result_bytes = m->reserved;
    ReleaseSemaphore(&m->guard);
    return rc;
}

static LONG copy_buffer(struct McpHubBuffer *b, const char *text, size_t n)
{
    b->length = (ULONG)n;
    if (n > b->capacity || (n && !b->data)) return -1;
    if (n) memcpy(b->data, text, n);
    return 1;
}

LONG managed_catalog(mcp_managed *m, ULONG id, struct McpHubBuffer *b)
{
    const char *text;
    size_t n;
    mcp_hub_info info;
    int slot;
    LONG rc = 0;
    if (!owns(m) || !b || m->broken) return 0;
    ObtainSemaphore(&m->guard);
    if (active(m) && (slot = peer_slot(m, id)) >= 0 &&
        !mcp_hub_catalog(m->hub, slot, &text, &n) && !mcp_hub_info_of(m->hub, slot, &info)) {
        b->generation = info.gen;
        rc = copy_buffer(b, text, n);
    }
    ReleaseSemaphore(&m->guard);
    return rc;
}

LONG managed_submit(mcp_managed *m, ULONG id, const char *tool, const char *args, LONG *why)
{
    int slot, i, reason = MCP_HUB_Q_NOTREADY;
    LONG op = -1;
    if (why) *why = reason;
    if (!owns(m) || m->broken) return -1;
    ObtainSemaphore(&m->guard);
    if (active(m)) {
        slot = peer_slot(m, id);
        if (slot < 0) reason = MCP_HUB_Q_NOSERVER;
        else {
            ULONG bytes = m->peers[slot].budget;
            for (i = 0; i < MCP_HUB_REQS && m->results[i].data; i++) ;
            reason = MCP_HUB_Q_FULL;
            if (i < MCP_HUB_REQS && bytes <= m->result_budget - m->reserved && m->next_id < 0x7fffffffUL) {
                managed_result *r = &m->results[i];
                reason = MCP_HUB_Q_NOMEM;
                if ((r->data = AllocVec(bytes, MEMF_ANY))) {
                    r->request = mcp_hub_call(m->hub, slot, tool, args, r, &reason);
                    if (r->request >= 0) {
                        r->capacity = bytes;
                        r->result.peer = id;
                        r->result.operation = ++m->next_id;
                        op = (LONG)m->next_id;
                        m->reserved += bytes;
                        kick(m);   /* also arm expiry when every worker is occupied */
                    } else {
                        FreeVec(r->data);
                        r->data = NULL;
                    }
                }
            }
        }
    }
    ReleaseSemaphore(&m->guard);
    if (why) *why = reason;
    return op;
}

LONG managed_cancel(mcp_managed *m, ULONG op)
{
    int i;
    LONG taken = 0;
    if (!owns(m) || m->broken) return 0;
    ObtainSemaphore(&m->guard);
    for (i = 0; active(m) && i < MCP_HUB_REQS; i++) {
        managed_result *r = &m->results[i];
        if (r->data && !r->ready && r->result.operation == op) {
            taken = mcp_hub_cancel(m->hub, r->request);
            break;
        }
    }
    ReleaseSemaphore(&m->guard);
    return taken;
}

LONG managed_take(mcp_managed *m, struct McpHubResult *result, struct McpHubBuffer *b)
{
    int i;
    LONG rc = 0;
    if (!owns(m) || !result || !b || m->broken) return 0;
    ObtainSemaphore(&m->guard);
    for (i = 0; i < MCP_HUB_REQS; i++) {
        managed_result *r = &m->results[i];
        if (!r->ready) continue;
        *result = r->result;
        b->generation = r->result.generation;
        rc = copy_buffer(b, r->data, r->result.length);
        if (rc == 1) {
            m->reserved -= r->capacity;
            FreeVec(r->data);
            memset(r, 0, sizeof *r);
        }
        break;
    }
    ReleaseSemaphore(&m->guard);
    return rc;
}

LONG managed_close(mcp_managed *m)
{
    int done;
    if (!owns(m)) return -1;
    if (m->broken) return 0;
    ObtainSemaphore(&m->guard);
    m->closing = 1;
    kick(m);
    done = m->exited && !m->reserved;
    ReleaseSemaphore(&m->guard);
    if (!done) return 0;
    Forbid();
    Remove((struct Node *)&m->link);
    m->base->b_nmanaged--;
    m->base->b_holds--;
    Permit();
    m->magic = 0;
    FreeVec(m);
    return 1;
}

void managed_task_gone(mcp_managed *m, ULONG id)
{
    int i;
    if (m->owner_id == id) {
        m->owner = NULL;
        kick(m);
    }
    if (m->coordinator_id == id) {
        m->pool.owner = NULL;
        m->broken = 1;
        notify(m);
    }
    for (i = 0; i < PLAT_MAX_WORKERS; i++)
        if (m->pool.wk[i].task && GetETaskID(m->pool.wk[i].task) == id) {
            m->pool.wk[i].task = NULL;
            m->broken = 1;
            kick(m);
            notify(m);
        }
}

/* Native backend for mcp_hub.c. Each lane retains its negotiated era and
 * owns its buffers. Workers are shared by the group's lanes. */
struct mcp_hub_caller {
    mcp_ccall *call;
    uint64_t turn;
#ifdef MCP_TEST_HUB_STACK
    mcp_managed *managed;
#endif
};

mcp_hub_caller *mcp_hub_caller_new(void *ctx, const mcp_hub_server *s, const char **why)
{
    mcp_managed *m = ctx;
    mcp_hub_caller *c = AllocVec(sizeof *c, MEMF_ANY | MEMF_CLEAR);
    ULONG nodes = (ULONG)(s->answer / 8);
    struct TagItem t[] = {
        { MCPC_Address, s->ip }, { MCPC_Port, s->port }, { MCPC_Path, (IPTR)s->path },
        { MCPC_Host, (IPTR)s->host }, { MCPC_Era, (IPTR)s->era }, { MCPC_Error, (IPTR)why },
        { MCPC_Request, MCP_HUB_ARGS_MAX + 2048 }, { MCPC_Answer, s->answer }, { MCPC_List, s->answer },
        { MCPC_Nodes, nodes > 2048 ? 2048 : nodes }, { MCPC_ListNodes, nodes > 2048 ? 2048 : nodes },
        { MCPC_TlsCA, (IPTR)s->tls_ca }, { MCPC_TlsName, (IPTR)s->tls_name },
        { MCPC_AuthToken, (IPTR)s->token }, { TAG_DONE, 0 }
    };
    if (!c) { *why = "no memory for call lane"; return NULL; }
    if (!(c->call = call_create(m->base, t))) { FreeVec(c); return NULL; }
#ifdef MCP_TEST_HUB_STACK
    c->managed = m;
#endif
    return c;
}

void mcp_hub_caller_free(mcp_hub_caller *c)
{
    call_dispose(c->call);
    FreeVec(c);
}

int mcp_hub_caller_arm(mcp_hub_caller *c) { return call_turn(c->call, &c->turn) ? 0 : -1; }
void mcp_hub_caller_cancel(mcp_hub_caller *c) { call_cancel(c->call, &c->turn); }
void mcp_hub_caller_disarm(mcp_hub_caller *c) { (void)c; }

void mcp_hub_caller_run(mcp_hub_caller *c, const char *method, const char *tool, const char *args,
                        uint32_t deadline, mcp_hub_res *r)
{
    ULONG len = 0;
#ifdef MCP_TEST_HUB_STACK
    struct stack_sample probe = paint(&probe);
    ULONG used;
#endif
    r->outcome = (int)call_run_until(c->call, method, tool, args, deadline);
    r->effect = (int)call_query(c->call, MCPQC_EFFECT);
    r->kind = (int)call_query(c->call, MCPQC_KIND);
    if (r->outcome == MCPR_OK && call_answer(c->call, &r->text, &len)) r->len = len;
#ifdef MCP_TEST_HUB_STACK
    used = sampled(&probe);
    ObtainSemaphore(&c->managed->guard);
    if (used > c->managed->sampled_worker) c->managed->sampled_worker = used;
    ReleaseSemaphore(&c->managed->guard);
#endif
}
