/* rexxhost - an application with an ARexx port, for twoprov: VERSION answers, SLOW answers
 * after 6 s, KEEP keeps the message until Ctrl-D, DIE ends without replying to anything. */
#include <dos/dos.h>
#include <rexx/storage.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/rexxsyslib.h>
#include <string.h>
#include <stdio.h>
struct RxsLib *RexxSysBase;
static void reply(struct RexxMsg *m, LONG rc, const char *r)
{
    m->rm_Result1 = rc;
    m->rm_Result2 = r && (m->rm_Action & 1 << RXFB_RESULT) ? (IPTR)CreateArgstring((STRPTR)r, strlen(r)) : 0;
    ReplyMsg(&m->rm_Node);
}
int main(void)
{
    struct MsgPort *p = CreateMsgPort();
    struct RexxMsg *m, *kept[8];
    int n = 0;
    RexxSysBase = (struct RxsLib *)OpenLibrary("rexxsyslib.library", 0);
    p->mp_Node.ln_Name = "TWOHOST";
    AddPort(p);
    for (;;) {
        ULONG s = Wait(1UL << p->mp_SigBit | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D);
        while ((m = (struct RexxMsg *)GetMsg(p)) != NULL) {
            const char *a = (const char *)m->rm_Args[0];
            if (!strcmp(a, "VERSION")) reply(m, 0, "twohost 1.0");
            else if (!strcmp(a, "SLOW")) { Delay(300); reply(m, 0, "late"); }
            else if (!strcmp(a, "KEEP") && n < 8) kept[n++] = m;
            else if (!strcmp(a, "DIE")) { RemPort(p); printf("gone with a message\n"); return 0; }
            else reply(m, 10, NULL);
        }
        if (s & SIGBREAKF_CTRL_D) while (n) reply(kept[--n], 0, "released");
        if (s & SIGBREAKF_CTRL_C) break;
    }
    RemPort(p);
    while ((m = (struct RexxMsg *)GetMsg(p)) != NULL) reply(m, 20, NULL);
    while (n) reply(kept[--n], 20, NULL);
    DeleteMsgPort(p);
    CloseLibrary((struct Library *)RexxSysBase);
    return 0;
}
