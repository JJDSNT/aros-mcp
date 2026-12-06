/* findtest deadline MS | cancel MS AFTER - ISSUE-0014: a find keeps to the time it was given,
 * also while mdnsd is away and it tries again once a second, and a cancel from another task ends
 * it at once, also during those waits. Prints the outcome, the time it took and what it found. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct Library *McpLibBase;
static APTR f;
static volatile LONG cancel_rc = -1;
static volatile ULONG after_ms;
static void canceller(void)
{
    uint64_t turn = 0;
    int i;
    for (i = 0; i < 250 && McpFindCount(f) != -1; i++) Delay(1);   /* -1 while it runs */
    McpFindTurn(f, &turn);
    Delay(after_ms / 20);
    cancel_rc = McpFindCancel(f, &turn);
}
static ULONG now_ms(void) { struct DateStamp d; DateStamp(&d); return (ULONG)d.ds_Minute * 60000 + (ULONG)d.ds_Tick * 20; }
int main(int argc, char **argv)
{
    struct TagItem t[] = { { MCPD_Max, 8 }, { TAG_DONE, 0 } };
    ULONG ms = argc > 2 ? (ULONG)atol(argv[2]) : 3000, t0, dt;
    LONG rc, n;
    int cancel = argc > 3 && !strcmp(argv[1], "cancel");
    if (argc < 3 || !(McpLibBase = OpenLibrary("mcp.library", 0)) || !(f = McpFindCreate(t))) return 20;
    if (cancel) {
        struct TagItem pt[] = { { NP_Entry, (IPTR)canceller }, { NP_Name, (IPTR)"findtest cancel" }, { TAG_DONE, 0 } };
        after_ms = (ULONG)atol(argv[3]);
        CreateNewProc(pt);
    }
    t0 = now_ms();
    rc = McpFindRun(f, ms);
    dt = now_ms() - t0;
    n = McpFindCount(f);
    Delay(10);
    printf("%s %lu: outcome %ld, took %lu ms, found %ld", argv[1], (unsigned long)ms, (long)rc, (unsigned long)dt, (long)n);
    if (cancel) printf(", cancel %ld after %lu ms", (long)cancel_rc, (unsigned long)after_ms);
    printf("\n");
    McpFindDispose(f);
    CloseLibrary(McpLibBase);
    return 0;
}
