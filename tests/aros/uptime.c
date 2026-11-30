/* uptime [SECONDS] - GetUpTime(), ReadEClock() and GetSysTime() read in a loop: steps back,
 * jumps ahead, resolution, cost. The clock the deadlines use must only go forward. */
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <stdio.h>
#include <stdlib.h>
struct Device *TimerBase;
static struct timerequest tr;
static ULONG freq;
static unsigned long long rd(int k)
{
    struct timeval t;
    struct EClockVal e;
    if (k == 0) GetUpTime(&t);
    else if (k == 1) { freq = ReadEClock(&e); return ((unsigned long long)e.ev_hi << 32 | e.ev_lo) * 1000000ULL / freq; }
    else GetSysTime(&t);
    return (unsigned long long)t.tv_secs * 1000000ULL + t.tv_micro;
}
int main(int argc, char **argv)
{
    static const char *name[] = { "GetUpTime", "ReadEClock", "GetSysTime" };
    int k, secs = argc > 1 ? atoi(argv[1]) : 20;
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    for (k = 0; k < 3; k++) {
        unsigned long long t0 = rd(k), last = t0, t, step = ~0ULL, big = 0;
        unsigned long n = 0, back = 0, ahead = 0, same = 0;
        struct DateStamp d0, d;
        DateStamp(&d0);
        do {
            t = rd(k);
            n++;
            if (t < last) back++;
            else if (t == last) same++;
            else {
                if (t - last < step) step = t - last;
                if (t - last > big) big = t - last;
                if (t - last > 900000) ahead++;
            }
            last = t;
            if (!(n & 255)) DateStamp(&d);
        } while (n < 256 || (n & 255) || (d.ds_Tick - d0.ds_Tick) + (d.ds_Minute - d0.ds_Minute) * 3000 < secs * 50);
        printf("%s: %lu readings, back %lu, ahead by 0.9 s or more %lu, same %lu, least step %lu us, largest %lu us, elapsed %lu ms, %lu ns each\n", name[k], n, back, ahead, same,
               (unsigned long)step, (unsigned long)big, (unsigned long)((last - t0) / 1000), (unsigned long)((unsigned long long)(last - t0) * 1000 / n));
    }
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
