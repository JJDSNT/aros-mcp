/* Memory cost of creating and ending processes, and of our worker start and
 * join, without Run or Break. */
#include "../../src/net/plat.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>

static struct Task *me;
static void empty(void) { Forbid(); Signal(me, SIGBREAKF_CTRL_E); }
static plat net;
static void nothing(void *a, int i) { (void)a; (void)i; }

static long run(const char *what, int kind, int n)
{
    long before, after;
    int i, round;
    for (round = 0; round < 4; round++) {
        Delay(20);
        before = (long)AvailMem(MEMF_ANY);
        for (i = 0; i < n; i++) {
            if (kind == 0) {
                struct TagItem t[] = { { NP_Entry, (IPTR)empty }, { NP_Name, (IPTR)"probe" }, { TAG_DONE, 0 } };
                SetSignal(0, SIGBREAKF_CTRL_E);
                if (CreateNewProc(t)) Wait(SIGBREAKF_CTRL_E);
            } else if (kind == 1) { plat_workers_start(&net, 2, 16384, nothing, NULL); plat_workers_join(&net); }
            else if (kind == 2) { plat_done(&net); plat_init(&net); }
            else if (kind == 3) {
                struct TagItem t[] = { { NP_Entry, (IPTR)empty }, { NP_Name, (IPTR)"probe" },
                    { NP_Input, 0 }, { NP_Output, 0 }, { NP_Error, 0 }, { NP_CloseInput, FALSE }, { NP_CloseOutput, FALSE },
                    { NP_CopyVars, FALSE }, { NP_WindowPtr, 0 }, { TAG_DONE, 0 } };
                SetSignal(0, SIGBREAKF_CTRL_E);
                if (CreateNewProc(t)) Wait(SIGBREAKF_CTRL_E);
            }
        }
        Delay(20);
        after = (long)AvailMem(MEMF_ANY);
        printf("%s x%d: %ld\n", what, n, after - before);
    }
    return 0;
}

int main(void)
{
    me = FindTask(NULL);
    if (!plat_init(&net)) return 20;
    run("nothing", 9, 20);
    run("empty process", 0, 20);
    run("process, no files/vars", 3, 20);
    run("workers start+join", 1, 20);
    run("plat init/done", 2, 20);
    plat_done(&net);
    return 0;
}
