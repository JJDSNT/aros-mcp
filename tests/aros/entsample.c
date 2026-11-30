/* The values entropy.resource's software collector reads (upstream 83004d5cc9),
 * printed raw, plus candidate sources it does not read. Run once per boot. */
#include <exec/execbase.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <proto/battclock.h>
#include <stdio.h>
struct Device *TimerBase;
static struct timerequest tr;
static ULONG seq;
static void collect(const char *tag)
{
    UBYTE here, buffer[128];
    volatile ULONG spin;
    ULONG d, i, j;
    struct ExecBase *s = SysBase;
    d = s->DispCount; i = s->IdleCount;
    printf("%s stack %08lx buf %08lx task %08lx ready %08lx wait %08lx disp %lu idle %lu q %04x%04x nest %02x%02x%04x%02x mem %lu large %lu", tag,
        (ULONG)&here, (ULONG)buffer, (ULONG)FindTask(NULL), (ULONG)s->TaskReady.lh_Head, (ULONG)s->TaskWait.lh_Head, d, i,
        s->Quantum, s->Elapsed, (UBYTE)s->IDNestCnt, (UBYTE)s->TDNestCnt, s->SysFlags, s->AttnResched, AvailMem(MEMF_ANY), AvailMem(MEMF_ANY | MEMF_LARGEST));
    j = (d ^ i ^ seq) & 0x3ff;
    for (spin = 0; spin <= j; spin++) ;
    printf(" jit %08lx\n", (s->DispCount - d) ^ ((s->IdleCount - i) << 8) ^ (ULONG)spin);
    seq++;
}
int main(void)
{
    struct EClockVal e;
    struct timeval tv;
    APTR BattClockBase;
    int k;
    setvbuf(stdout, NULL, _IOFBF, 8192);
    collect("A");
    collect("B");
    if (!OpenDevice("timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0)) {
        TimerBase = tr.tr_node.io_Device;
        printf("E");
        for (k = 0; k < 16; k++) { ReadEClock(&e); printf(" %08lx", (ULONG)e.ev_lo); Delay(1); }
        GetSysTime(&tv);
        printf("\nT %lu.%06lu\n", (ULONG)tv.tv_secs, (ULONG)tv.tv_micro);
        CloseDevice((struct IORequest *)&tr);
    }
    BattClockBase = OpenResource("battclock.resource");
    if (BattClockBase) printf("C %lu\n", ReadBattClock());
    return 0;
}
