/* Control for the memory check of libtest: free memory over rounds of load, open, close and
 * unload of any disk library, or over idle rounds ("-"), to tell the system's own drift
 * from what a library keeps.  usage: memloop NAME|- [ROUNDS] */
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>

#define MAXR 400

static int gone(const char *name)
{
    struct Library *l;
    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, name);
    if (l && !l->lib_OpenCnt) RemLibrary(l);
    l = (struct Library *)FindName(&SysBase->LibList, name);
    Permit();
    return l == 0;
}

int main(int argc, char **argv)
{
    static ULONG freemem[MAXR + 1];
    const char *name = argc > 1 ? argv[1] : "-";
    int rounds = argc > 2 ? atoi(argv[2]) : 60, i, ok = 1, idle = name[0] == '-';
    long long first = 0, second = 0;
    struct Library *l;
    if (rounds < 2 || rounds > MAXR) rounds = 60;
    if (!idle && (!(l = OpenLibrary(name, 0)) || (CloseLibrary(l), !gone(name)))) {
        printf("%s: cannot be loaded and unloaded\n", name);
        return 10;
    }
    freemem[0] = AvailMem(MEMF_ANY);
    for (i = 1; i <= rounds && ok; i++) {
        if (idle) Delay(1);
        else if (!(l = OpenLibrary(name, 0))) ok = 0;
        else { CloseLibrary(l); ok = gone(name); }
        freemem[i] = AvailMem(MEMF_ANY);
    }
    for (i = 0; i <= rounds; i += 10) printf("%s round %d free %lu\n", name, i, (unsigned long)freemem[i]);
    for (i = 1; i <= rounds / 2; i++) first += freemem[i];
    for (; i <= rounds / 2 * 2; i++) second += freemem[i];
    printf("%s: %s; mean free, first half minus second: %ld bytes; first round to last: %ld\n", name,
           ok ? "all rounds done" : "a round FAILED", (long)((first - second) / (rounds / 2)),
           (long)freemem[0] - (long)freemem[rounds]);
    return ok ? 0 : 10;
}
