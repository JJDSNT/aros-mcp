/* mcptls.library (ISSUE-0013 T3): see mcptls.h. Built without startup code or a C library
 * (mcptls_crt.c gives the few C functions mbedTLS needs); opens dos.library itself, for the time.
 * Expunge is refused while an instance exists or the library is open; a refused expunge leaves
 * LIBF_DELEXP set and the last close finishes it. */
#include <exec/types.h>
#include <exec/resident.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <aros/libcall.h>
#include <aros/asmcall.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include "mcptls.h"
#include "../net/mcp_tls.h"

#define LIBVER 0
#define LIBREV 2

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;

struct TlsBase {
    struct Library lib;
    BPTR seglist;
};

static const char libname[] = MCPTLS_NAME;
static const char libid[] = "mcptls.library 0.2 (6.12.2026) internal, unstable\r\n";

/* Under Forbid() (exec calls Open, Close and Expunge so). Must not wait. */
static BPTR unload(struct TlsBase *b)
{
    BPTR seg;
    if (b->lib.lib_OpenCnt || mcp_tls_instances()) {
        b->lib.lib_Flags |= LIBF_DELEXP;
        return BNULL;
    }
    seg = b->seglist;
    Remove(&b->lib.lib_Node);
    CloseLibrary((struct Library *)DOSBase);
    FreeMem((UBYTE *)b - b->lib.lib_NegSize, b->lib.lib_NegSize + b->lib.lib_PosSize);
    return seg;
}

AROS_LH1(struct Library *, Open, AROS_LHA(ULONG, version, D0), struct TlsBase *, b, 1, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)version;
    b->lib.lib_OpenCnt++;
    b->lib.lib_Flags &= ~LIBF_DELEXP;
    return &b->lib;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Close, struct TlsBase *, b, 2, Mcptls)
{
    AROS_LIBFUNC_INIT
    if (b->lib.lib_OpenCnt) b->lib.lib_OpenCnt--;
    if (b->lib.lib_OpenCnt == 0 && (b->lib.lib_Flags & LIBF_DELEXP)) return unload(b);
    return BNULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(BPTR, Expunge, AROS_LHA(struct TlsBase *, extra, D0), struct TlsBase *, b, 3, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)extra;
    return unload(b);
    AROS_LIBFUNC_EXIT
}

AROS_LH0(IPTR, Null, struct TlsBase *, b, 4, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH2(ULONG, TlsSize, AROS_LHA(LONG, conns, D0), AROS_LHA(ULONG, heap, D1), struct TlsBase *, b, 5, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (ULONG)mcp_tls_size((int)conns, heap);
    AROS_LIBFUNC_EXIT
}

AROS_LH7(CONST_STRPTR, TlsInit, AROS_LHA(APTR, mem, A0), AROS_LHA(ULONG, size, D0), AROS_LHA(LONG, conns, D1),
         AROS_LHA(ULONG, heap, D2), AROS_LHA(CONST_STRPTR, cert, A1), AROS_LHA(CONST_STRPTR, key, A2),
         AROS_LHA(APTR *, out, A3), struct TlsBase *, b, 6, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (CONST_STRPTR)mcp_tls_init(mem, size, (int)conns, heap, (const char *)cert, (const char *)key, (mcp_tls **)out);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(APTR, TlsTransport, AROS_LHA(APTR, t, A0), struct TlsBase *, b, 7, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (APTR)mcp_tls_transport((mcp_tls *)t);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(void, TlsFree, AROS_LHA(APTR, t, A0), struct TlsBase *, b, 8, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    if (t) mcp_tls_free((mcp_tls *)t);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(IPTR, TlsQuery, AROS_LHA(APTR, t, A0), AROS_LHA(ULONG, what, D0), struct TlsBase *, b, 9, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    switch (what) {
    case MCPTLS_Q_IN_USE: return t ? (IPTR)mcp_tls_in_use((mcp_tls *)t) : 0;
    case MCPTLS_Q_PEAK: return t ? (IPTR)mcp_tls_peak((mcp_tls *)t) : 0;
    case MCPTLS_Q_REFUSED: return t ? (IPTR)mcp_tls_refused((mcp_tls *)t) : 0;
    case MCPTLS_Q_INSTANCES: return (IPTR)mcp_tls_instances();
    case MCPTLS_Q_GLOBAL_PEAK: return (IPTR)mcp_tls_global_peak();
    case MCPTLS_Q_REVISION: return LIBREV;
    case MCPTLS_Q_FLAGS: return t ? (IPTR)mcp_tls_client_flags((mcp_tls *)t) : 0;
    }
    return (IPTR)-1;
    AROS_LIBFUNC_EXIT
}

AROS_LH5(CONST_STRPTR, TlsClientInit, AROS_LHA(APTR, mem, A0), AROS_LHA(ULONG, size, D0), AROS_LHA(ULONG, heap, D1),
         AROS_LHA(CONST_STRPTR, ca, A1), AROS_LHA(APTR *, out, A2), struct TlsBase *, b, 10, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return (CONST_STRPTR)mcp_tls_client_init(mem, size, heap, (const char *)ca, (mcp_tls **)out);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(LONG, TlsClientName, AROS_LHA(APTR, t, A0), AROS_LHA(CONST_STRPTR, name, A1), struct TlsBase *, b, 11, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return t ? mcp_tls_client_name((mcp_tls *)t, (const char *)name) : -1;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(CONST_STRPTR, TlsClientWhy, AROS_LHA(APTR, t, A0), struct TlsBase *, b, 12, Mcptls)
{
    AROS_LIBFUNC_INIT
    (void)b;
    return t ? (CONST_STRPTR)mcp_tls_client_why((mcp_tls *)t) : NULL;
    AROS_LIBFUNC_EXIT
}

static const APTR functable[] = {
    &AROS_SLIB_ENTRY(Open, Mcptls, 1),
    &AROS_SLIB_ENTRY(Close, Mcptls, 2),
    &AROS_SLIB_ENTRY(Expunge, Mcptls, 3),
    &AROS_SLIB_ENTRY(Null, Mcptls, 4),
    &AROS_SLIB_ENTRY(TlsSize, Mcptls, 5),
    &AROS_SLIB_ENTRY(TlsInit, Mcptls, 6),
    &AROS_SLIB_ENTRY(TlsTransport, Mcptls, 7),
    &AROS_SLIB_ENTRY(TlsFree, Mcptls, 8),
    &AROS_SLIB_ENTRY(TlsQuery, Mcptls, 9),
    &AROS_SLIB_ENTRY(TlsClientInit, Mcptls, 10),
    &AROS_SLIB_ENTRY(TlsClientName, Mcptls, 11),
    &AROS_SLIB_ENTRY(TlsClientWhy, Mcptls, 12),
    (APTR)-1
};

AROS_UFH3(struct Library *, McptlsInit,
          AROS_UFHA(struct TlsBase *, b, D0),
          AROS_UFHA(BPTR, seglist, A0),
          AROS_UFHA(struct ExecBase *, sysbase, A6))
{
    AROS_USERFUNC_INIT
    SysBase = sysbase;
    if (!(DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 39))) {
        FreeMem((UBYTE *)b - b->lib.lib_NegSize, b->lib.lib_NegSize + b->lib.lib_PosSize);
        return NULL;
    }
    b->lib.lib_Node.ln_Type = NT_LIBRARY;
    b->lib.lib_Node.ln_Name = (char *)libname;
    b->lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->lib.lib_Version = LIBVER;
    b->lib.lib_Revision = LIBREV;
    b->lib.lib_IdString = (APTR)libid;
    b->seglist = seglist;
    return &b->lib;
    AROS_USERFUNC_EXIT
}

static const IPTR inittab[4] = {
    sizeof(struct TlsBase), (IPTR)functable, 0, (IPTR)McptlsInit
};

const struct Resident McptlsTag __attribute__((used)) = {
    .rt_MatchWord = RTC_MATCHWORD, .rt_MatchTag = (struct Resident *)&McptlsTag,
    .rt_EndSkip = (APTR)(&McptlsTag + 1), .rt_Flags = RTF_AUTOINIT, .rt_Version = LIBVER,
    .rt_Type = NT_LIBRARY, .rt_Pri = 0, .rt_Name = (char *)libname,
    .rt_IdString = (char *)libid, .rt_Init = (APTR)inittab, .rt_Revision = LIBREV
};

/* LoadSeg()ed and run as a program, the library does nothing. */
__attribute__((section(".aros.startup"))) int McptlsNoRun(void) { return -1; }
