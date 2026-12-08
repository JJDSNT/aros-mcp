/* mcp.library: L1 to L5 of ISSUE-0012. Internal and unstable: no public header, no
 * stable vector, no version promise. Built without startup code or a C library; it opens
 * dos.library and utility.library itself.
 *
 * Expunge is refused while anything holds the library: a live opener, an endpoint in use, a
 * client call running, a provider session pinned (the reason is visible: Query MCPQ_WHY). What
 * a task that is gone abandoned is recovered (L5, mcplib_life.c): its opens are taken off, its
 * endpoints stop and are freed once nothing of them is pinned, its running calls are marked so
 * that nobody signals it. Operations that are not quiescent are never recovered: a lent call of a
 * provider that died stays quarantined until the endpoint's owner proves it. A refused expunge
 * leaves LIBF_DELEXP set and the last close finishes it. */
#include "../app/mcp_build.h"
#include <exec/types.h>
#include <exec/resident.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <aros/libcall.h>
#include <aros/asmcall.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include "mcplib_int.h"

#define LIBNAME "mcp.library"
#define LIBVER 0
#define LIBREV 8

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct Library *UtilityBase;

static const char libname[] = LIBNAME;
static const char libid[] = "mcp.library 0.8 (8.12.2026) internal, unstable [" MCP_BUILD "]\r\n";

void lib_hook_install(struct McpBase *b);
void lib_hook_remove(struct McpBase *b);
void lib_free_calls(struct McpBase *b);

/* Under Forbid() (exec calls Open, Close and Expunge so). Must not wait. */
static BPTR unload(struct McpBase *b)
{
    BPTR seg;
    lib_reclaim(b);
    if (b->b_lib.lib_OpenCnt || b->b_holds || b->b_running) {
        b->b_lib.lib_Flags |= LIBF_DELEXP;
        b->b_refused++;
        return BNULL;
    }
    seg = b->b_seglist;
    Remove(&b->b_lib.lib_Node);
    lib_hook_remove(b);
    lib_free_calls(b);              /* never disposed: no opener is left who could reach them */
    CloseLibrary(UtilityBase);
    CloseLibrary((struct Library *)DOSBase);
    FreeMem((UBYTE *)b - b->b_lib.lib_NegSize, b->b_lib.lib_NegSize + b->b_lib.lib_PosSize);
    return seg;
}

/* Who opened, by task identity; a bounded table. */
static void opener(struct McpBase *b, int delta)
{
    ULONG id = GetETaskID(FindTask(NULL));
    int i, free_ = -1;
    for (i = 0; i < MAX_OPENERS; i++) {
        if (id && b->b_openers[i].id == id) {
            if (delta < 0 && b->b_openers[i].count == 0) break;
            b->b_openers[i].count += (ULONG)delta;
            if (b->b_openers[i].count == 0) {
                b->b_openers[i].id = 0;
                lib_orphan_by(b, id);   /* it let go of the library: what it made is abandoned */
            }
            return;
        }
        if (!b->b_openers[i].id && free_ < 0) free_ = i;
    }
    if (delta > 0 && id && free_ >= 0) { b->b_openers[free_].id = id; b->b_openers[free_].count = 1; return; }
    if (delta > 0) b->b_untracked++;
    else if (b->b_untracked) b->b_untracked--;
}

AROS_LH1(struct Library *, Open, AROS_LHA(ULONG, version, D0), struct McpBase *, b, 1, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)version;
    b->b_lib.lib_OpenCnt++;
    b->b_lib.lib_Flags &= ~LIBF_DELEXP;
    b->b_opens++;
    opener(b, 1);
    return &b->b_lib;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Close, struct McpBase *, b, 2, Mcp)
{
    AROS_LIBFUNC_INIT
    b->b_closes++;
    opener(b, -1);
    if (b->b_lib.lib_OpenCnt) b->b_lib.lib_OpenCnt--;
    if (b->b_lib.lib_OpenCnt == 0 && (b->b_lib.lib_Flags & LIBF_DELEXP))
        return unload(b);
    return BNULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(BPTR, Expunge, AROS_LHA(struct McpBase *, extra, D0), struct McpBase *, b, 3, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)extra;
    return unload(b);
    AROS_LIBFUNC_EXIT
}

AROS_LH0(IPTR, Null, struct McpBase *, b, 4, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return 0;
    AROS_LIBFUNC_EXIT
}

/* Private: counts for the tests. Neutral words, not MCP ones (capability-layer.md). */
AROS_LH1(IPTR, Query, AROS_LHA(ULONG, what, D0), struct McpBase *, b, 5, Mcp)
{
    AROS_LIBFUNC_INIT
    IPTR r;
    Forbid();
    switch (what) {
    case MCPQ_OPENS: r = b->b_opens; break;
    case MCPQ_CLOSES: r = b->b_closes; break;
    case MCPQ_REFUSED: r = b->b_refused; break;
    case MCPQ_HOLDS: r = b->b_holds; break;
    case MCPQ_REVISION: r = LIBREV; break;
    case MCPQ_ENDPOINTS: r = b->b_endpoints; break;
    case MCPQ_WHY: r = lib_why(b); break;
    case MCPQ_RECOVERED: r = b->b_recovered; break;
    case MCPQ_RECLAIMED: r = b->b_reclaimed; break;
    case MCPQ_RUNNING: r = b->b_running; break;
    case MCPQ_CALLS: r = b->b_ncalls; break;
    case MCPQ_ASYNC: r = b->b_nasync; break;
    case MCPQ_MANAGED: r = b->b_nmanaged; break;
    case MCPQ_HOOKED: r = (IPTR)b->b_hooked; break;
    case MCPQ_ORPHANS: {
        struct MinNode *n;
        r = 0;
        for (n = b->b_eps.mlh_Head; n->mln_Succ; n = n->mln_Succ) r += (IPTR)ep_orphaned((mcp_ep *)n);
        break;
    }
    default: r = (IPTR)-1; break;
    }
    Permit();
    return r;
    AROS_LIBFUNC_EXIT
}

/* Endpoint: TagItems to create, plain vectors for the rest (ISSUE-0012, choice 4). */
AROS_LH1(APTR, EpCreate, AROS_LHA(struct TagItem *, tags, A0), struct McpBase *, b, 6, Mcp)
{
    AROS_LIBFUNC_INIT
    return ep_create(b, tags);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(CONST_STRPTR, EpAddTool, AROS_LHA(APTR, ep, A0), AROS_LHA(struct TagItem *, tags, A1),
         struct McpBase *, b, 7, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (CONST_STRPTR)ep_add_tool(ep, tags);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(CONST_STRPTR, EpStart, AROS_LHA(APTR, ep, A0), struct McpBase *, b, 8, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (CONST_STRPTR)ep_start(ep);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, EpStop, AROS_LHA(APTR, ep, A0), struct McpBase *, b, 9, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return ep_stop(ep);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, EpDispose, AROS_LHA(APTR, ep, A0), struct McpBase *, b, 10, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return ep_dispose(ep);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(IPTR, EpQuery, AROS_LHA(APTR, ep, A0), AROS_LHA(ULONG, what, D0), struct McpBase *, b, 11, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return ep_query(ep, what);
    AROS_LIBFUNC_EXIT
}

/* What a plain tool calls: the core's writer and argument readers. */
#define W1(N, off, call) \
    AROS_LH1(void, N, AROS_LHA(mcp_writer *, w, A0), struct McpBase *, b, off, Mcp) \
    { AROS_LIBFUNC_INIT (void)b; call; AROS_LIBFUNC_EXIT }
W1(WObj, 12, mcp_w_obj(w))
W1(WObjEnd, 13, mcp_w_obj_end(w))
W1(WArr, 14, mcp_w_arr(w))
W1(WArrEnd, 15, mcp_w_arr_end(w))
W1(WNull, 22, mcp_w_null(w))

AROS_LH2(void, WKey, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(const char *, k, A1), struct McpBase *, b, 16, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_key(w, k); AROS_LIBFUNC_EXIT }
AROS_LH3(void, WStr, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(const char *, s, A1), AROS_LHA(ULONG, n, D0),
         struct McpBase *, b, 17, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_str(w, s, n); AROS_LIBFUNC_EXIT }
AROS_LH2(void, WCstr, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(const char *, s, A1), struct McpBase *, b, 18, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_cstr(w, s); AROS_LIBFUNC_EXIT }
AROS_LH3(void, WLatin1, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(const char *, s, A1), AROS_LHA(ULONG, n, D0),
         struct McpBase *, b, 19, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_latin1(w, s, n); AROS_LIBFUNC_EXIT }
AROS_LH2(void, WInt, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(const int64_t *, v, A1), struct McpBase *, b, 20, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_int(w, *v); AROS_LIBFUNC_EXIT }
AROS_LH2(void, WBool, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(LONG, v, D0), struct McpBase *, b, 21, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_bool(w, (int)v); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, JGet, AROS_LHA(const mcp_doc *, d, A0), AROS_LHA(LONG, o, D0), AROS_LHA(const char *, k, A1),
         struct McpBase *, b, 23, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return mcp_json_get(d, (int)o, k); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, JInt, AROS_LHA(const mcp_doc *, d, A0), AROS_LHA(LONG, n, D0), AROS_LHA(int64_t *, out, A1),
         struct McpBase *, b, 24, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return mcp_json_int(d, (int)n, out); AROS_LIBFUNC_EXIT }
AROS_LH4(LONG, JStrCopy, AROS_LHA(const mcp_doc *, d, A0), AROS_LHA(LONG, n, D0), AROS_LHA(char *, buf, A1),
         AROS_LHA(ULONG, cap, D1), struct McpBase *, b, 25, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return (LONG)mcp_json_str_copy(d, (int)n, buf, cap); AROS_LIBFUNC_EXIT }

/* Provider sessions (L3): the endpoint's side, then the provider's. */
AROS_LH2(APTR, EpSessionOpen, AROS_LHA(APTR, ep, A0), AROS_LHA(struct TagItem *, tags, A1), struct McpBase *, b, 26, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return ep_session_open(ep, tags); AROS_LIBFUNC_EXIT }
AROS_LH2(void, EpSessionGone, AROS_LHA(APTR, se, A0), AROS_LHA(LONG, ended, D0), struct McpBase *, b, 27, Mcp)
{ AROS_LIBFUNC_INIT (void)b; ep_session_gone(se, ended); AROS_LIBFUNC_EXIT }
AROS_LH2(IPTR, EpSessionQuery, AROS_LHA(APTR, se, A0), AROS_LHA(ULONG, what, D0), struct McpBase *, b, 28, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return ep_session_query(se, what); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, EpSessionGen, AROS_LHA(APTR, se, A0), AROS_LHA(uint64_t *, out, A1), struct McpBase *, b, 29, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return ep_session_gen(se, out); AROS_LIBFUNC_EXIT }
AROS_LH2(mcp_pcall *, ProvTake, AROS_LHA(mcp_session *, se, A0), AROS_LHA(const uint64_t *, gen, A1), struct McpBase *, b, 30, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_take(se, gen); AROS_LIBFUNC_EXIT }
AROS_LH4(LONG, ProvAnswer, AROS_LHA(mcp_pcall *, c, A0), AROS_LHA(const uint64_t *, serial, A1), AROS_LHA(ULONG, len, D0),
         AROS_LHA(LONG, err, D1), struct McpBase *, b, 31, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_answer(c, serial, len, err); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, ProvClose, AROS_LHA(mcp_session *, se, A0), AROS_LHA(const uint64_t *, gen, A1), struct McpBase *, b, 32, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_close(se, gen); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, ProvOver, AROS_LHA(mcp_session *, se, A0), AROS_LHA(const uint64_t *, gen, A1), struct McpBase *, b, 33, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_over(se, gen); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, ProvWanted, AROS_LHA(mcp_pcall *, c, A0), AROS_LHA(const uint64_t *, serial, A1), struct McpBase *, b, 34, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_wanted(c, serial); AROS_LIBFUNC_EXIT }
AROS_LH2(void, ProvSignal, AROS_LHA(mcp_session *, se, A0), AROS_LHA(const uint64_t *, gen, A1), struct McpBase *, b, 35, Mcp)
{ AROS_LIBFUNC_INIT (void)b; prov_signal(se, gen); AROS_LIBFUNC_EXIT }
AROS_LH4(LONG, ProvSetWake, AROS_LHA(mcp_session *, se, A0), AROS_LHA(const uint64_t *, gen, A1), AROS_LHA(struct Task *, task, A2),
         AROS_LHA(ULONG, mask, D0), struct McpBase *, b, 36, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return prov_set_wake(se, gen, task, mask); AROS_LIBFUNC_EXIT }
AROS_LH5(LONG, JParse, AROS_LHA(const char *, t, A0), AROS_LHA(ULONG, n, D0), AROS_LHA(mcp_node *, nodes, A1),
         AROS_LHA(LONG, cap, D1), AROS_LHA(mcp_doc *, d, A2), struct McpBase *, b, 37, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return mcp_json_parse(t, n, nodes, (int)cap, d); AROS_LIBFUNC_EXIT }
AROS_LH4(LONG, JStrEq, AROS_LHA(const mcp_doc *, d, A0), AROS_LHA(LONG, node, D0), AROS_LHA(const char *, str, A1),
         AROS_LHA(ULONG, n, D1), struct McpBase *, b, 38, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return mcp_json_str_eq(d, (int)node, str, n); AROS_LIBFUNC_EXIT }
AROS_LH3(void, WInit, AROS_LHA(mcp_writer *, w, A0), AROS_LHA(char *, buf, A1), AROS_LHA(ULONG, cap, D0), struct McpBase *, b, 39, Mcp)
{ AROS_LIBFUNC_INIT (void)b; mcp_w_init(w, buf, cap); AROS_LIBFUNC_EXIT }

/* Client calls (L4); nothing of the endpoint. */
AROS_LH1(APTR, CallCreate, AROS_LHA(struct TagItem *, tags, A0), struct McpBase *, b, 40, Mcp)
{ AROS_LIBFUNC_INIT return call_create(b, tags); AROS_LIBFUNC_EXIT }
AROS_LH4(LONG, CallRun, AROS_LHA(APTR, c, A0), AROS_LHA(const char *, method, A1), AROS_LHA(const char *, tool, A2),
         AROS_LHA(const char *, args, A3), struct McpBase *, b, 41, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_run(c, method, tool, args); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, CallCancel, AROS_LHA(APTR, c, A0), AROS_LHA(const uint64_t *, turn, A1), struct McpBase *, b, 42, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_cancel(c, turn); AROS_LIBFUNC_EXIT }
AROS_LH2(IPTR, CallQuery, AROS_LHA(APTR, c, A0), AROS_LHA(ULONG, what, D0), struct McpBase *, b, 43, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_query(c, what); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, CallTurn, AROS_LHA(APTR, c, A0), AROS_LHA(uint64_t *, out, A1), struct McpBase *, b, 44, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_turn(c, out); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, CallAnswer, AROS_LHA(APTR, c, A0), AROS_LHA(const char **, text, A1), AROS_LHA(ULONG *, len, A2),
         struct McpBase *, b, 45, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_answer(c, text, len); AROS_LIBFUNC_EXIT }
AROS_LH1(LONG, CallDispose, AROS_LHA(APTR, c, A0), struct McpBase *, b, 46, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return call_dispose(c); AROS_LIBFUNC_EXIT }

/* Discovery (ISSUE-0014); nothing of the endpoint. */
AROS_LH1(APTR, FindCreate, AROS_LHA(struct TagItem *, tags, A0), struct McpBase *, b, 47, Mcp)
{ AROS_LIBFUNC_INIT return find_create(b, tags); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, FindRun, AROS_LHA(APTR, f, A0), AROS_LHA(ULONG, ms, D0), struct McpBase *, b, 48, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_run(f, ms); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, FindCancel, AROS_LHA(APTR, f, A0), AROS_LHA(const uint64_t *, turn, A1), struct McpBase *, b, 49, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_cancel(f, turn); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, FindTurn, AROS_LHA(APTR, f, A0), AROS_LHA(uint64_t *, out, A1), struct McpBase *, b, 50, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_turn(f, out); AROS_LIBFUNC_EXIT }
AROS_LH1(LONG, FindCount, AROS_LHA(APTR, f, A0), struct McpBase *, b, 51, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_count(f); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, FindEntry, AROS_LHA(APTR, f, A0), AROS_LHA(ULONG, i, D0), AROS_LHA(struct McpFound *, out, A1),
         struct McpBase *, b, 52, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_entry(f, i, out); AROS_LIBFUNC_EXIT }
AROS_LH1(LONG, FindDispose, AROS_LHA(APTR, f, A0), struct McpBase *, b, 53, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return find_dispose(f); AROS_LIBFUNC_EXIT }

AROS_LH1(APTR, AsyncCreate, AROS_LHA(struct TagItem *, tags, A0), struct McpBase *, b, 54, Mcp)
{ AROS_LIBFUNC_INIT return async_create(b, tags); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, AsyncSubmit, AROS_LHA(APTR, a, A0), AROS_LHA(const struct McpAsyncRequest *, req, A1),
         AROS_LHA(uint64_t *, id, A2), struct McpBase *, b, 55, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return async_submit(a, req, id); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, AsyncCancel, AROS_LHA(APTR, a, A0), AROS_LHA(const uint64_t *, id, A1), struct McpBase *, b, 56, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return async_cancel(a, id); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, AsyncTake, AROS_LHA(APTR, a, A0), AROS_LHA(struct McpAsyncResult *, out, A1),
         struct McpBase *, b, 57, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return async_take(a, out); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, AsyncRelease, AROS_LHA(APTR, a, A0), AROS_LHA(const uint64_t *, id, A1), struct McpBase *, b, 58, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return async_release(a, id); AROS_LIBFUNC_EXIT }
AROS_LH1(LONG, AsyncClose, AROS_LHA(APTR, a, A0), struct McpBase *, b, 59, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return async_close(a); AROS_LIBFUNC_EXIT }

AROS_LH1(APTR, HubCreate, AROS_LHA(struct TagItem *, t, A0),
         struct McpBase *, b, 60, Mcp)
{ AROS_LIBFUNC_INIT return managed_create(b, t); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, HubAdd, AROS_LHA(APTR, h, A0), AROS_LHA(const mcp_hub_server *, s, A1), AROS_LHA(const char **, w, A2),
         struct McpBase *, b, 61, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_add(h, s, w); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, HubPeer, AROS_LHA(APTR, h, A0), AROS_LHA(ULONG, p, D0), AROS_LHA(ULONG, a, D1),
         struct McpBase *, b, 62, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_peer_action(h, p, a); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, HubInfo, AROS_LHA(APTR, h, A0), AROS_LHA(ULONG, p, D0), AROS_LHA(struct McpHubInfo *, o, A1),
         struct McpBase *, b, 63, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_info(h, p, o); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, HubCatalog, AROS_LHA(APTR, h, A0), AROS_LHA(ULONG, p, D0), AROS_LHA(struct McpHubBuffer *, o, A1),
         struct McpBase *, b, 64, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_catalog(h, p, o); AROS_LIBFUNC_EXIT }
AROS_LH5(LONG, HubSubmit, AROS_LHA(APTR, h, A0), AROS_LHA(ULONG, p, D0), AROS_LHA(const char *, t, A1), AROS_LHA(const char *, a, A2), AROS_LHA(LONG *, w, A3),
         struct McpBase *, b, 65, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_submit(h, p, t, a, w); AROS_LIBFUNC_EXIT }
AROS_LH2(LONG, HubCancel, AROS_LHA(APTR, h, A0), AROS_LHA(ULONG, id, D0),
         struct McpBase *, b, 66, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_cancel(h, id); AROS_LIBFUNC_EXIT }
AROS_LH3(LONG, HubTake, AROS_LHA(APTR, h, A0), AROS_LHA(struct McpHubResult *, o, A1), AROS_LHA(struct McpHubBuffer *, buf, A2),
         struct McpBase *, b, 67, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_take(h, o, buf); AROS_LIBFUNC_EXIT }
AROS_LH1(LONG, HubClose, AROS_LHA(APTR, h, A0),
         struct McpBase *, b, 68, Mcp)
{ AROS_LIBFUNC_INIT (void)b; return managed_close(h); AROS_LIBFUNC_EXIT }

static const APTR functable[] = {
    &AROS_SLIB_ENTRY(Open, Mcp, 1),
    &AROS_SLIB_ENTRY(Close, Mcp, 2),
    &AROS_SLIB_ENTRY(Expunge, Mcp, 3),
    &AROS_SLIB_ENTRY(Null, Mcp, 4),
    &AROS_SLIB_ENTRY(Query, Mcp, 5),
    &AROS_SLIB_ENTRY(EpCreate, Mcp, 6),
    &AROS_SLIB_ENTRY(EpAddTool, Mcp, 7),
    &AROS_SLIB_ENTRY(EpStart, Mcp, 8),
    &AROS_SLIB_ENTRY(EpStop, Mcp, 9),
    &AROS_SLIB_ENTRY(EpDispose, Mcp, 10),
    &AROS_SLIB_ENTRY(EpQuery, Mcp, 11),
    &AROS_SLIB_ENTRY(WObj, Mcp, 12),
    &AROS_SLIB_ENTRY(WObjEnd, Mcp, 13),
    &AROS_SLIB_ENTRY(WArr, Mcp, 14),
    &AROS_SLIB_ENTRY(WArrEnd, Mcp, 15),
    &AROS_SLIB_ENTRY(WKey, Mcp, 16),
    &AROS_SLIB_ENTRY(WStr, Mcp, 17),
    &AROS_SLIB_ENTRY(WCstr, Mcp, 18),
    &AROS_SLIB_ENTRY(WLatin1, Mcp, 19),
    &AROS_SLIB_ENTRY(WInt, Mcp, 20),
    &AROS_SLIB_ENTRY(WBool, Mcp, 21),
    &AROS_SLIB_ENTRY(WNull, Mcp, 22),
    &AROS_SLIB_ENTRY(JGet, Mcp, 23),
    &AROS_SLIB_ENTRY(JInt, Mcp, 24),
    &AROS_SLIB_ENTRY(JStrCopy, Mcp, 25),
    &AROS_SLIB_ENTRY(EpSessionOpen, Mcp, 26),
    &AROS_SLIB_ENTRY(EpSessionGone, Mcp, 27),
    &AROS_SLIB_ENTRY(EpSessionQuery, Mcp, 28),
    &AROS_SLIB_ENTRY(EpSessionGen, Mcp, 29),
    &AROS_SLIB_ENTRY(ProvTake, Mcp, 30),
    &AROS_SLIB_ENTRY(ProvAnswer, Mcp, 31),
    &AROS_SLIB_ENTRY(ProvClose, Mcp, 32),
    &AROS_SLIB_ENTRY(ProvOver, Mcp, 33),
    &AROS_SLIB_ENTRY(ProvWanted, Mcp, 34),
    &AROS_SLIB_ENTRY(ProvSignal, Mcp, 35),
    &AROS_SLIB_ENTRY(ProvSetWake, Mcp, 36),
    &AROS_SLIB_ENTRY(JParse, Mcp, 37),
    &AROS_SLIB_ENTRY(JStrEq, Mcp, 38),
    &AROS_SLIB_ENTRY(WInit, Mcp, 39),
    &AROS_SLIB_ENTRY(CallCreate, Mcp, 40),
    &AROS_SLIB_ENTRY(CallRun, Mcp, 41),
    &AROS_SLIB_ENTRY(CallCancel, Mcp, 42),
    &AROS_SLIB_ENTRY(CallQuery, Mcp, 43),
    &AROS_SLIB_ENTRY(CallTurn, Mcp, 44),
    &AROS_SLIB_ENTRY(CallAnswer, Mcp, 45),
    &AROS_SLIB_ENTRY(CallDispose, Mcp, 46),
    &AROS_SLIB_ENTRY(FindCreate, Mcp, 47),
    &AROS_SLIB_ENTRY(FindRun, Mcp, 48),
    &AROS_SLIB_ENTRY(FindCancel, Mcp, 49),
    &AROS_SLIB_ENTRY(FindTurn, Mcp, 50),
    &AROS_SLIB_ENTRY(FindCount, Mcp, 51),
    &AROS_SLIB_ENTRY(FindEntry, Mcp, 52),
    &AROS_SLIB_ENTRY(FindDispose, Mcp, 53),
    &AROS_SLIB_ENTRY(AsyncCreate, Mcp, 54),
    &AROS_SLIB_ENTRY(AsyncSubmit, Mcp, 55),
    &AROS_SLIB_ENTRY(AsyncCancel, Mcp, 56),
    &AROS_SLIB_ENTRY(AsyncTake, Mcp, 57),
    &AROS_SLIB_ENTRY(AsyncRelease, Mcp, 58),
    &AROS_SLIB_ENTRY(AsyncClose, Mcp, 59),
    &AROS_SLIB_ENTRY(HubCreate, Mcp, 60),
    &AROS_SLIB_ENTRY(HubAdd, Mcp, 61),
    &AROS_SLIB_ENTRY(HubPeer, Mcp, 62),
    &AROS_SLIB_ENTRY(HubInfo, Mcp, 63),
    &AROS_SLIB_ENTRY(HubCatalog, Mcp, 64),
    &AROS_SLIB_ENTRY(HubSubmit, Mcp, 65),
    &AROS_SLIB_ENTRY(HubCancel, Mcp, 66),
    &AROS_SLIB_ENTRY(HubTake, Mcp, 67),
    &AROS_SLIB_ENTRY(HubClose, Mcp, 68),
    (APTR)-1
};

AROS_UFH3(struct Library *, McpInit,
          AROS_UFHA(struct McpBase *, b, D0),
          AROS_UFHA(BPTR, seglist, A0),
          AROS_UFHA(struct ExecBase *, sysbase, A6))
{
    AROS_USERFUNC_INIT
    SysBase = sysbase;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    if (!DOSBase || !UtilityBase) {
        if (DOSBase) CloseLibrary((struct Library *)DOSBase);
        if (UtilityBase) CloseLibrary(UtilityBase);
        FreeMem((UBYTE *)b - b->b_lib.lib_NegSize, b->b_lib.lib_NegSize + b->b_lib.lib_PosSize);
        return NULL;
    }
    b->b_lib.lib_Node.ln_Type = NT_LIBRARY;
    b->b_lib.lib_Node.ln_Name = (char *)libname;
    b->b_lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->b_lib.lib_Version = LIBVER;
    b->b_lib.lib_Revision = LIBREV;
    b->b_lib.lib_IdString = (APTR)libid;
    b->b_seglist = seglist;
    b->b_holds = b->b_opens = b->b_closes = b->b_refused = b->b_endpoints = 0;
    NEWLIST((struct List *)&b->b_eps);
    NEWLIST((struct List *)&b->b_calls);
    NEWLIST((struct List *)&b->b_finds);
    NEWLIST((struct List *)&b->b_async);
    NEWLIST((struct List *)&b->b_managed);
    lib_hook_install(b);
    return &b->b_lib;
    AROS_USERFUNC_EXIT
}

static const IPTR inittab[4] = {
    sizeof(struct McpBase), (IPTR)functable, 0, (IPTR)McpInit
};

const struct Resident McpTag __attribute__((used)) = {
    .rt_MatchWord = RTC_MATCHWORD, .rt_MatchTag = (struct Resident *)&McpTag,
    .rt_EndSkip = (APTR)(&McpTag + 1), .rt_Flags = RTF_AUTOINIT, .rt_Version = LIBVER,
    .rt_Type = NT_LIBRARY, .rt_Pri = 0, .rt_Name = (char *)libname,
    .rt_IdString = (char *)libid, .rt_Init = (APTR)inittab, .rt_Revision = LIBREV
};

/* LoadSeg()ed and run as a program, the library does nothing. */
__attribute__((section(".aros.startup"))) int McpNoRun(void) { return -1; }
