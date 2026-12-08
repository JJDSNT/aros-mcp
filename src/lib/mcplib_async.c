/* Experimental single-peer HTTP execution. The owner admits and drains one
 * operation at a time. A library process runs the same client as CallRun. */
#include "mcplib_int.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/utility.h>
#define __KERNEL_NOLIBBASE__
#include <proto/kernel.h>
#define __TIMER_NOLIBBASE__
#include <proto/timer.h>
#include <string.h>

#define ASYNC_STACK 65536
#define ASYNC_MAGIC 0x4d434153UL

enum { AS_EMPTY, AS_PENDING, AS_ACTIVE, AS_READY, AS_TAKEN };

struct mcp_async {
    struct MinNode link;
    struct McpBase *base;
    ULONG magic;
    struct SignalSemaphore sem;
    struct Task *owner, *worker;
    ULONG owner_id, wake, worker_id, worker_wake;
    int closing, exited, worker_lost;
    int state;
    mcp_ccall *call;
    struct MsgPort *clock_port;
    struct timerequest *clock;
    int clock_open;
    uint32_t deadline;
    ULONG timeout;
    uint64_t turn, id;
    struct McpAsyncResult result;
    char path[1024], name[256], version[256];
    char method[MCP_ASYNC_METHOD_MAX + 1], tool[MCP_ASYNC_TOOL_MAX + 1], args[MCP_ASYNC_ARGS_MAX + 1];
    int has_tool, has_args;
};

static int copy_string(char *dest, size_t cap, const char *source)
{
    size_t i;
    if (!source) { dest[0] = 0; return 1; }
    for (i = 0; i < cap; i++) {
        dest[i] = source[i];
        if (!dest[i]) return 1;
    }
    return 0;
}

static uint32_t now(const mcp_async *a)
{
    struct Device *TimerBase = a->clock->tr_node.io_Device;
    struct timeval t;
    GetUpTime(&t);
    return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_usec / 1000u;
}

/* L5 task notification and signal target publication share Exec exclusion.
 * The provisional native profile requires uniprocessor task exclusion. */
static void notify(mcp_async *a)
{
    Forbid();
    if (a->owner) Signal(a->owner, a->wake);
    Permit();
}

static mcp_async *owned(mcp_async *a)
{
    struct Task *self = FindTask(NULL);
    return a && a->magic == ASYNC_MAGIC && a->owner == self &&
           a->owner_id == GetETaskID(self) ? a : NULL;
}

static void clear_args(mcp_async *a)
{
    volatile char *p = a->args;
    size_t left = sizeof a->args;
    while (left--) *p++ = 0;
}

/* Exited publishes the last worker reference. The process returns with
 * Forbid held, as in the AROS platform worker epilogue. */
static void worker_exit(mcp_async *a, BYTE bit)
{
    Forbid();
    a->worker = NULL;
    a->worker_id = a->worker_wake = 0;
    if (bit >= 0) FreeSignal(bit);
    a->exited = 1;
    if (a->owner) Signal(a->owner, a->wake);
    ReleaseSemaphore(&a->sem);
}

static void worker_entry(void)
{
    struct Task *self = FindTask(NULL);
    mcp_async *a = self->tc_UserData;
    BYTE bit = AllocSignal(-1);
    ULONG mask;

    ObtainSemaphore(&a->sem);
    if (bit < 0) {
        if (a->state == AS_PENDING) {
            a->result.id = a->id;
            a->result.outcome = MCPR_NONET;
            a->state = AS_READY;
            clear_args(a);
        }
        worker_exit(a, bit);
        return;
    }
    mask = 1UL << bit;
    Forbid();
    a->worker = self;
    a->worker_id = GetETaskID(self);
    a->worker_wake = mask;
    Permit();

    for (;;) {
        struct McpAsyncResult result = {0};
        if (a->state == AS_PENDING) {
            a->state = AS_ACTIVE;
            result.id = a->id;
            ReleaseSemaphore(&a->sem);
            result.outcome = call_run_until(a->call, a->method, a->has_tool ? a->tool : NULL,
                                            a->has_args ? a->args : NULL, a->deadline);
            result.effect = (LONG)call_query(a->call, MCPQC_EFFECT);
            result.kind = (LONG)call_query(a->call, MCPQC_KIND);
            result.status = (LONG)call_query(a->call, MCPQC_STATUS);
            if (result.outcome == MCPR_OK) call_answer(a->call, &result.text, &result.length);
            ObtainSemaphore(&a->sem);
            clear_args(a);
            a->result = result;
            a->state = AS_READY;
            notify(a);
        }
        if (a->closing || !a->owner) break;
        ReleaseSemaphore(&a->sem);
        Wait(mask);
        ObtainSemaphore(&a->sem);
    }
    worker_exit(a, bit);
}

static void destroy(mcp_async *a)
{
    if (a->call) call_dispose(a->call);
    if (a->clock_open) CloseDevice((struct IORequest *)a->clock);
    if (a->clock) DeleteIORequest((struct IORequest *)a->clock);
    if (a->clock_port) DeleteMsgPort(a->clock_port);
    Forbid();
    Remove((struct Node *)&a->link);
    a->base->b_nasync--;
    a->base->b_holds--;
    Permit();
    a->magic = 0;
    FreeVec(a);
}

mcp_async *async_create(struct McpBase *b, struct TagItem *tags)
{
    const char **why = (const char **)GetTagData(MCPC_Error, 0, tags);
    ULONG wake = (ULONG)GetTagData(MCPA_AsyncWake, 0, tags);
    ULONG timeout = (ULONG)GetTagData(MCPC_TimeoutMs, 35000, tags);
    struct Task *self = FindTask(NULL);
    APTR KernelBase = OpenResource("kernel.resource");
    mcp_async *a;
    const char *error = "no memory for async client";
    struct TagItem call_tags[] = {
        { MCPC_Path, 0 }, { MCPC_Name, 0 }, { MCPC_Version, 0 }, { TAG_MORE, (IPTR)tags }
    };
    struct TagItem process[] = {
        { NP_Entry, (IPTR)worker_entry }, { NP_Name, (IPTR)"mcp client" },
        { NP_StackSize, ASYNC_STACK }, { NP_UserData, 0 }, { TAG_DONE, 0 }
    };

    if (why) *why = NULL;
    if (!KernelBase || KrnGetCPUCount() != 1 || !b->b_hooked || !GetETaskID(self)) {
        if (why) *why = "experimental async client requires single-CPU Exec with task notifications";
        return NULL;
    }
    if (!wake || (wake & (wake - 1)) || !(self->tc_SigAlloc & wake) ||
        !timeout || timeout > MCP_ASYNC_TIMEOUT_MAX) {
        if (why) *why = "async client requires one allocated wake bit and a bounded timeout";
        return NULL;
    }
    if (GetTagData(MCPC_AuthToken, 0, tags) && !GetTagData(MCPC_TlsCA, 0, tags) &&
        !GetTagData(MCPA_AsyncLabAuth, 0, tags)) {
        if (why) *why = "async client Bearer requires TLS or the explicit lab option";
        return NULL;
    }
    if (!(a = AllocVec(sizeof *a, MEMF_ANY | MEMF_CLEAR))) {
        if (why) *why = error;
        return NULL;
    }
    a->base = b;
    a->owner = self;
    a->owner_id = GetETaskID(self);
    a->wake = wake;
    a->timeout = timeout;
    a->magic = ASYNC_MAGIC;
    InitSemaphore(&a->sem);
    Forbid();
    if (b->b_nasync >= MCP_ASYNC_CONTEXTS) {
        Permit();
        FreeVec(a);
        if (why) *why = "async client context limit";
        return NULL;
    }
    b->b_nasync++;
    b->b_holds++;
    AddTail((struct List *)&b->b_async, (struct Node *)&a->link);
    Permit();

    error = "async client path, name or version too long";
    if (!copy_string(a->path, sizeof a->path, (const char *)GetTagData(MCPC_Path, (IPTR)"/mcp", tags)) ||
        !copy_string(a->name, sizeof a->name, (const char *)GetTagData(MCPC_Name, (IPTR)"mcp.library", tags)) ||
        !copy_string(a->version, sizeof a->version, (const char *)GetTagData(MCPC_Version, (IPTR)"0", tags)))
        goto failed;
    call_tags[0].ti_Data = (IPTR)a->path;
    call_tags[1].ti_Data = (IPTR)a->name;
    call_tags[2].ti_Data = (IPTR)a->version;
    if (!(a->call = call_create(b, call_tags))) {
        error = why && *why ? *why : "could not create the async client's call";
        goto failed;
    }
    error = "could not open async client clock";
    if (!(a->clock_port = CreateMsgPort())) goto failed;
    if (!(a->clock = (struct timerequest *)CreateIORequest(a->clock_port, sizeof *a->clock))) goto failed;
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)a->clock, 0)) goto failed;
    a->clock_open = 1;
    process[3].ti_Data = (IPTR)a;
    error = "could not start async client process";
    if (!CreateNewProc(process)) goto failed;
    return a;

failed:
    destroy(a);
    if (why) *why = error;
    return NULL;
}

LONG async_submit(mcp_async *a, const struct McpAsyncRequest *request, uint64_t *out)
{
    ULONG timeout;
    LONG status = MCPR_BADARGS;
    if (!(a = owned(a)) || !request || !request->method || !*request->method || !out) return status;
    if (a->worker_lost) return MCPR_CLOSED;
    timeout = request->timeout_ms ? request->timeout_ms : a->timeout;
    if (timeout > MCP_ASYNC_TIMEOUT_MAX) return status;
    ObtainSemaphore(&a->sem);
    if (a->closing || a->exited || a->worker_lost) status = MCPR_CLOSED;
    else if (a->state != AS_EMPTY) status = MCPR_BUSY;
    else if (copy_string(a->method, sizeof a->method, request->method) &&
             copy_string(a->tool, sizeof a->tool, request->tool)) {
        if (copy_string(a->args, sizeof a->args, request->args) && call_turn(a->call, &a->turn)) {
            a->has_tool = request->tool != NULL;
            a->has_args = request->args != NULL;
            a->deadline = now(a) + timeout;
            a->state = AS_PENDING;
            *out = ++a->id;
            if (a->worker) Signal(a->worker, a->worker_wake);
            status = MCPR_OK;
        } else clear_args(a);
    }
    ReleaseSemaphore(&a->sem);
    return status;
}

LONG async_cancel(mcp_async *a, const uint64_t *id)
{
    LONG cancelled = 0;
    if (!(a = owned(a)) || !id || a->worker_lost) return 0;
    ObtainSemaphore(&a->sem);
    if (!a->worker_lost && a->id == *id && (a->state == AS_PENDING || a->state == AS_ACTIVE))
        cancelled = call_cancel(a->call, &a->turn);
    ReleaseSemaphore(&a->sem);
    return cancelled;
}

LONG async_take(mcp_async *a, struct McpAsyncResult *out)
{
    LONG taken = 0;
    if (!(a = owned(a)) || !out || a->worker_lost) return 0;
    ObtainSemaphore(&a->sem);
    if (a->state == AS_READY) {
        *out = a->result;
        a->state = AS_TAKEN;
        taken = 1;
    }
    ReleaseSemaphore(&a->sem);
    return taken;
}

LONG async_release(mcp_async *a, const uint64_t *id)
{
    LONG released = 0;
    if (!(a = owned(a)) || !id || a->worker_lost) return 0;
    ObtainSemaphore(&a->sem);
    if (a->state == AS_TAKEN && a->id == *id) {
        a->state = AS_EMPTY;
        released = 1;
    }
    ReleaseSemaphore(&a->sem);
    return released;
}

LONG async_close(mcp_async *a)
{
    int done;
    if (!(a = owned(a))) return -1;
    if (a->worker_lost) return 0;
    ObtainSemaphore(&a->sem);
    a->closing = 1;
    if (!a->worker_lost && (a->state == AS_PENDING || a->state == AS_ACTIVE)) call_cancel(a->call, &a->turn);
    if (a->worker) Signal(a->worker, a->worker_wake);
    done = a->exited && a->state == AS_EMPTY;
    ReleaseSemaphore(&a->sem);
    if (done) destroy(a);
    return done;
}

/* Task removal cannot wait. Revoke the wake target and let a bounded active
 * run finish. Keep unproved storage and any owner-affine resources pinned. */
void async_task_gone(mcp_async *a, ULONG id)
{
    if (a->worker_id == id && a->worker) {
        a->worker = NULL;
        a->worker_id = a->worker_wake = 0;
        a->worker_lost = 1;
        if (a->owner) Signal(a->owner, a->wake);
    }
    if (a->owner_id == id && a->owner) {
        a->owner = NULL;
        if (a->worker) Signal(a->worker, a->worker_wake);
    }
}
