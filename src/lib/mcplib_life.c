/* mcp.library, L5 of ISSUE-0012: references abandoned by a task that is gone, told apart from
 * operations that are not quiescent (guideline 4).
 *
 * task.resource tells of a task about to go (TNA_REMOVED), in the context of whoever removes it,
 * not under Forbid(), and the hook must not wait (aros-matter's coordinator, as dnssd.library uses
 * it). So the hook only marks, under Forbid(), and signals; the owner acts (principle 27):
 * - the dead task's opens are taken off the count, and counted as recovered;
 * - its endpoints are marked orphaned and their process is signalled; it stops its own loop, and
 *   the next expunge frees the endpoint once stopped and nothing of it pinned;
 * - a provider session whose wake task it was forgets that task at once (nobody signals a dead
 *   task) and is declared gone by the endpoint's process, not proven ended: what was lent stays;
 * - its running calls are marked abandoned: no cancel signals it, and the call is no longer
 *   counted as running.
 * Identity is GetETaskID(), never an address. Without task.resource, or for a notice missed, the
 * expunge asks FindTaskByPID() about every opener and creator it knows. */
#include "mcplib_int.h"
#include <exec/tasks.h>
#include <resources/task.h>
#include <proto/exec.h>
#define __TASK_NOLIBBASE__
#include <proto/task.h>

static APTR TaskResBase;

AROS_UFH3(static IPTR, task_removed,
    AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(struct Task *, caller, A2),
    AROS_UFHA(struct TaskNotifyMsg *, tnm, A1))
{
    AROS_USERFUNC_INIT
    ULONG id;
    (void)caller;
    if (!tnm || tnm->tnm_Action != TNA_REMOVED || !tnm->tnm_Task) return 0;
    if (!(id = GetETaskID(tnm->tnm_Task))) return 0;
    Forbid();
    lib_task_gone(hook->h_Data, id);
    Permit();
    return 0;
    AROS_USERFUNC_EXIT
}

void lib_hook_install(struct McpBase *b)
{
    TaskResBase = OpenResource((CONST_STRPTR)"task.resource");
    b->b_taskres = TaskResBase;
    if (!TaskResBase) return;
    b->b_hook.h_Entry = (HOOKFUNC)task_removed;
    b->b_hook.h_Data = b;
    b->b_hooked = AddTaskNotifyHook(&b->b_hook) ? 1 : 0;
}

/* From the expunge, under Forbid(): RemTaskNotifyHook() takes a semaphore, which may wait and so
 * break the Forbid() for a moment; the library is already out of the list, nobody can open it. */
void lib_hook_remove(struct McpBase *b)
{
    if (b->b_hooked) RemTaskNotifyHook(&b->b_hook);
    b->b_hooked = 0;
}

/* Under Forbid(). */
void lib_orphan_by(struct McpBase *b, ULONG id)
{
    struct MinNode *n;
    if (!id) return;
    for (n = b->b_eps.mlh_Head; n->mln_Succ; n = n->mln_Succ) ep_task_gone((mcp_ep *)n, id);
    for (n = b->b_async.mlh_Head; n->mln_Succ; n = n->mln_Succ) async_task_gone((mcp_async *)n, id);
    for (n = b->b_managed.mlh_Head; n->mln_Succ; n = n->mln_Succ) managed_task_gone((mcp_managed *)n, id);
}

/* Under Forbid(): everything the task with this identity held. */
void lib_task_gone(struct McpBase *b, ULONG id)
{
    struct MinNode *n;
    int i;
    for (i = 0; i < MAX_OPENERS; i++)
        if (b->b_openers[i].id == id) {
            ULONG k = b->b_openers[i].count;
            if (k > b->b_lib.lib_OpenCnt) k = b->b_lib.lib_OpenCnt;
            b->b_lib.lib_OpenCnt -= (UWORD)k;
            b->b_recovered += k;
            b->b_openers[i].id = 0;
            b->b_openers[i].count = 0;
        }
    lib_orphan_by(b, id);
    for (n = b->b_calls.mlh_Head; n->mln_Succ; n = n->mln_Succ) call_task_gone((mcp_ccall *)n, id);
    for (n = b->b_finds.mlh_Head; n->mln_Succ; n = n->mln_Succ) find_task_gone((mcp_find *)n, id);
}

/* Under Forbid(). Openers and creators the hook did not tell of; then frees what can be freed.
 * Returns how many endpoints it freed. */
int lib_reclaim(struct McpBase *b)
{
    struct MinNode *n, *next;
    int i, k = 0;
    for (i = 0; i < MAX_OPENERS; i++)
        if (b->b_openers[i].id && !FindTaskByPID(b->b_openers[i].id)) lib_task_gone(b, b->b_openers[i].id);
    for (n = b->b_eps.mlh_Head; (next = n->mln_Succ) != NULL; n = next)
        if (ep_reclaimable((mcp_ep *)n)) {
            Remove((struct Node *)n);
            ep_free((mcp_ep *)n);
            b->b_holds--;
            b->b_reclaimed++;
            k++;
        }
    return k;
}

/* Why an expunge would be refused now. */
ULONG lib_why(struct McpBase *b)
{
    struct MinNode *n;
    ULONG w = 0;
    if (b->b_lib.lib_OpenCnt) w |= MCPW_OPENERS;
    if (b->b_running) w |= MCPW_RUNNING;
    if (b->b_nasync) w |= MCPW_ASYNC;
    if (b->b_nmanaged) w |= MCPW_MANAGED;
    for (n = b->b_eps.mlh_Head; n->mln_Succ; n = n->mln_Succ) {
        w |= ep_orphaned((mcp_ep *)n) ? MCPW_ORPHANS : MCPW_ENDPOINTS;
        if (ep_pinned((mcp_ep *)n)) w |= MCPW_PINNED;
    }
    return w;
}

void lib_free_calls(struct McpBase *b)
{
    struct MinNode *n, *next;
    for (n = b->b_calls.mlh_Head; (next = n->mln_Succ) != NULL; n = next) {
        Remove((struct Node *)n);
        call_free((mcp_ccall *)n);
    }
    b->b_ncalls = 0;
    for (n = b->b_finds.mlh_Head; (next = n->mln_Succ) != NULL; n = next) {
        Remove((struct Node *)n);
        find_free((mcp_find *)n);
    }
}
