/* mcp.library, L1 of ISSUE-0012: the shell. Resident, open, close, expunge and private
 * vectors; nothing of MCP yet. Internal and unstable: no public header, no stable vector,
 * no version promise. Built without startup code or a C library.
 *
 * Expunge is refused while anything holds the library: an opener (lib_OpenCnt) or an
 * internal hold (b_holds, for what later steps start and must see stopped). A refused
 * expunge leaves LIBF_DELEXP set and the last close finishes it. An opener that dies
 * without closing keeps its count (ADR 006): the library is not unloaded then, and does
 * not guess. */
#include <exec/types.h>
#include <exec/resident.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <aros/libcall.h>
#include <aros/asmcall.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include "mcplib_priv.h"

#define LIBNAME "mcp.library"
#define LIBVER 0
#define LIBREV 1

struct McpBase {
    struct Library b_lib;
    BPTR b_seglist;
    ULONG b_holds;                  /* internal references; none in L1 */
    ULONG b_opens, b_closes, b_refused;
};

struct ExecBase *SysBase;

static const char libname[] = LIBNAME;
static const char libid[] = "mcp.library 0.1 (5.12.2026) internal, unstable\r\n";

static BPTR unload(struct McpBase *b)
{
    BPTR seg;
    if (b->b_lib.lib_OpenCnt || b->b_holds) {
        b->b_lib.lib_Flags |= LIBF_DELEXP;
        b->b_refused++;
        return BNULL;
    }
    seg = b->b_seglist;
    Remove(&b->b_lib.lib_Node);
    FreeMem((UBYTE *)b - b->b_lib.lib_NegSize, b->b_lib.lib_NegSize + b->b_lib.lib_PosSize);
    return seg;
}

AROS_LH1(struct Library *, Open, AROS_LHA(ULONG, version, D0), struct McpBase *, b, 1, Mcp)
{
    AROS_LIBFUNC_INIT
    (void)version;
    b->b_lib.lib_OpenCnt++;
    b->b_lib.lib_Flags &= ~LIBF_DELEXP;
    b->b_opens++;
    return &b->b_lib;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Close, struct McpBase *, b, 2, Mcp)
{
    AROS_LIBFUNC_INIT
    b->b_closes++;
    if (--b->b_lib.lib_OpenCnt == 0 && (b->b_lib.lib_Flags & LIBF_DELEXP))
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
    default: r = (IPTR)-1; break;
    }
    Permit();
    return r;
    AROS_LIBFUNC_EXIT
}

static const APTR functable[] = {
    &AROS_SLIB_ENTRY(Open, Mcp, 1),
    &AROS_SLIB_ENTRY(Close, Mcp, 2),
    &AROS_SLIB_ENTRY(Expunge, Mcp, 3),
    &AROS_SLIB_ENTRY(Null, Mcp, 4),
    &AROS_SLIB_ENTRY(Query, Mcp, 5),
    (APTR)-1
};

AROS_UFH3(struct Library *, McpInit,
          AROS_UFHA(struct McpBase *, b, D0),
          AROS_UFHA(BPTR, seglist, A0),
          AROS_UFHA(struct ExecBase *, sysbase, A6))
{
    AROS_USERFUNC_INIT
    SysBase = sysbase;
    b->b_lib.lib_Node.ln_Type = NT_LIBRARY;
    b->b_lib.lib_Node.ln_Name = (char *)libname;
    b->b_lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->b_lib.lib_Version = LIBVER;
    b->b_lib.lib_Revision = LIBREV;
    b->b_lib.lib_IdString = (APTR)libid;
    b->b_seglist = seglist;
    b->b_holds = b->b_opens = b->b_closes = b->b_refused = 0;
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
