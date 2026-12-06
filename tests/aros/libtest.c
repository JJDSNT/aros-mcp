/* L1 of ISSUE-0012: the shell of mcp.library. Open and close balance; expunge refused while
 * open and done when not, delayed or at once; the library reloaded with fresh counts
 * after it went; no memory kept by repeated load and unload; an opener that ends without
 * closing: its open recovered (L5) and the library unloads. Prints "ok" or "FAIL" lines. */
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include "../../src/lib/mcplib_priv.h"

static int fails;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)

static struct Library *loaded(void)
{
    struct Library *l;
    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, "mcp.library");
    Permit();
    return l;
}

/* RemLibrary() on the library if it is in the list; 1 if it is gone afterwards. */
static int expunge(void)
{
    struct Library *l;
    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, "mcp.library");
    if (l) RemLibrary(l);
    Permit();
    return loaded() == 0;
}

static volatile int orphan_runs, orphan_done;
static void orphan(void)
{
    struct Library *l;
    orphan_runs++;
    l = OpenLibrary("mcp.library", 0);
    (void)l;                        /* and ends without closing it */
    orphan_done = 1;
}

#define ROUNDS 60

int main(void)
{
    static ULONG freemem[ROUNDS + 1];
    struct Library *a, *b;
    ULONG unloaded, held, refused;
    long grew, load;
    int i, ok;

    CHECK(loaded() == 0, "not loaded at the start");

    a = OpenLibrary("mcp.library", 0);
    CHECK(a != 0, "opened");
    if (!a) return 20;
    b = OpenLibrary("mcp.library", 0);
    CHECK(b == a, "second open, same base");
    CHECK(a->lib_OpenCnt == 2 && McpQuery(a, MCPQ_OPENS) == 2, "open count 2, opens 2");
    CHECK(McpQuery(a, MCPQ_HOLDS) == 0 && McpQuery(a, MCPQ_REVISION) >= 5, "no holds, revision 5 or later");

    /* A newer version asked: the loader tries to put the old one out first (an expunge,
     * refused because it is open) and fails. */
    CHECK(OpenLibrary("mcp.library", 1) == 0, "version 1 asked: not given");
    CHECK(loaded() == a && a->lib_OpenCnt == 2, "the loaded one stays, count 2");
    refused = McpQuery(a, MCPQ_REFUSED);
    printf("info expunges refused for the version 1 request: %lu\n", (unsigned long)refused);
    a->lib_Flags &= ~LIBF_DELEXP;   /* as an Open would; the test asks for its own expunge next */

    CHECK(!expunge(), "expunge while open: refused, still loaded");
    CHECK(McpQuery(a, MCPQ_REFUSED) == refused + 1 && (a->lib_Flags & LIBF_DELEXP), "refusal counted, expunge delayed");
    CloseLibrary(b);
    CHECK(loaded() == a && a->lib_OpenCnt == 1, "one close: still loaded, count 1");
    CHECK(McpQuery(a, MCPQ_CLOSES) == 1, "closes 1");
    CloseLibrary(a);
    CHECK(loaded() == 0, "last close: delayed expunge done, unloaded");

    a = OpenLibrary("mcp.library", 0);
    CHECK(a && McpQuery(a, MCPQ_OPENS) == 1 && McpQuery(a, MCPQ_REFUSED) == 0, "reloaded with fresh counts");
    if (a) CloseLibrary(a);
    CHECK(loaded() != 0, "closed without an expunge asked: stays loaded");
    CHECK(expunge(), "expunge when not open: unloaded at once");

    /* Memory. Free memory on a running system moves by itself; what a leak does is grow
     * with the rounds. What one load takes is measured, then ROUNDS rounds are recorded
     * with no output between them, and the mean of the first half is compared with the
     * second's: the difference must stay below one load. */
    unloaded = AvailMem(MEMF_ANY);
    a = OpenLibrary("mcp.library", 0);
    held = AvailMem(MEMF_ANY);
    if (a) CloseLibrary(a);
    expunge();
    load = (long)unloaded - (long)held;
    ok = 1;
    freemem[0] = AvailMem(MEMF_ANY);
    for (i = 1; i <= ROUNDS && ok; i++) {
        a = OpenLibrary("mcp.library", 0);
        if (!a) { ok = 0; break; }
        CloseLibrary(a);
        if (!expunge()) ok = 0;
        freemem[i] = AvailMem(MEMF_ANY);
    }
    CHECK(ok, "%d rounds of load, open, close and unload", ROUNDS);
    printf("info one load takes %ld bytes\n", load);
    for (i = 0; i <= ROUNDS; i += 10) printf("info round %d free %lu\n", i, (unsigned long)freemem[i]);
    {
        long long first = 0, second = 0;
        for (i = 1; i <= ROUNDS / 2; i++) first += freemem[i];
        for (; i <= ROUNDS; i++) second += freemem[i];
        grew = (long)((first - second) / (ROUNDS / 2));
    }
    printf("info mean free, first half minus second: %ld bytes\n", grew);
    CHECK(load > 0 && grew < load, "no trend as large as one load");

    /* An opener ends without closing (L5): its task is gone, so its open is taken off, counted as
     * recovered, and the library unloads; before L5 the count stayed and the library with it. */
    {
        struct TagItem t[] = { { NP_Entry, (IPTR)orphan }, { NP_Name, (IPTR)"mcp orphan" }, { TAG_DONE, 0 } };
        CHECK(loaded() == 0, "not loaded before the orphan");
        CHECK(CreateNewProc(t) != 0, "an opener started");
        for (i = 0; i < 250 && !orphan_done; i++) Delay(2);
        Delay(10);
        a = loaded();
        CHECK(orphan_runs == 1 && orphan_done, "it ran once and ended");
        CHECK(a && a->lib_OpenCnt == 0 && McpQuery(a, MCPQ_RECOVERED) == 1, "its opener gone: its open recovered (count %d)",
              a ? a->lib_OpenCnt : -1);
        CHECK(expunge(), "then the library unloads");
    }

    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 10 : 0;
}
