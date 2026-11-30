/* CAMD: events that may never come. */
#include "prov.h"
#include <midi/camd.h>
#include <devices/timer.h>
static struct Library *CamdBase;
#include <proto/camd.h>
static struct Device *TimerBase;
#include <proto/timer.h>

static mcp_node sn[3][48];
static mcp_tool tools[3] = {
    { "midi_clusters", 0, "The CAMD clusters that exist now, from offset.", "{\"type\":\"object\",\"properties\":{\"offset\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":100000}},\"additionalProperties\":false}", sn[0], 48, 1, 1, 0, 0, { 0, 0, 0 } },
    { "midi_wait", 0, "Waits for the next note of the cluster test.in.0; gives up after ms.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":600000}},\"required\":[\"ms\"],\"additionalProperties\":false}",
      sn[1], 48, 1, 1, 0, 0, { 0, 0, 0 } },
    { "midi_waiting", 0, "How many calls of midi_wait are held now.", "{\"type\":\"object\",\"additionalProperties\":false}", sn[2], 48, 1, 1, 0, 0, { 0, 0, 0 } },
};
static uint32_t now(void) { struct timeval t; GetUpTime(&t); return (uint32_t)t.tv_secs * 1000 + (uint32_t)t.tv_micro / 1000; }

static void list(mcp_pcall *c)
{
    int64_t offset = number(c, "offset", 0), i = 0;
    struct MidiCluster *cl = 0;
    mcp_writer w;
    APTR lock;
    mcp_w_init(&w, c->buf, c->cap);
    mcp_w_obj(&w); mcp_w_key(&w, "clusters"); mcp_w_arr(&w);
    lock = LockCAMD(CD_Linkages);
    while ((cl = NextCluster(cl)) != 0) {
        const char *s = (const char *)cl->mcl_Node.ln_Name;
        if (i++ >= offset && i <= offset + 8) mcp_w_latin1(&w, s ? s : "", s ? length(s) : 0);
    }
    UnlockCAMD(lock);
    mcp_w_arr_end(&w); mcp_w_key(&w, "total"); mcp_w_int(&w, i); mcp_w_obj_end(&w);
    answer(c, c->serial, &w, 0);
}

static char *digits(char *t, int v) { char b[4]; int n = 0; do b[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 4); while (n) *t++ = b[--n]; return t; }

static void run(void)
{
    struct { mcp_pcall *c; uint64_t serial; uint32_t until; } wt[NCALLS];
    BYTE sig = AllocSignal(-1), msig = AllocSignal(-1);
    struct MsgPort *tp = CreateMsgPort();
    struct timerequest *tr = (struct timerequest *)CreateIORequest(tp, sizeof *tr);
    struct TagItem nt[] = { { MIDI_MsgQueue, 64 }, { MIDI_RecvSignal, msig }, { TAG_DONE, 0 } };
    struct TagItem lt[] = { { MLINK_Location, (IPTR)"test.in.0" }, { TAG_DONE, 0 } };
    struct MidiNode *node = 0;
    struct MidiLink *link = 0;
    int i, n = 0, armed = 0;
    mcp_pcall *c;
    MidiMsg m;
    for (i = 0; i < NCALLS; i++) wt[i].c = 0;
    OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)tr, 0);
    TimerBase = tr->tr_node.io_Device;
    CamdBase = OpenLibrary((CONST_STRPTR)"camd.library", 36);
    if (CamdBase && (node = CreateMidiA(nt)) != 0) link = AddMidiLinkA(node, MLTYPE_Receiver, lt);
    begin(sig);
    for (;;) {
        while ((c = api->take(session, gen)) != 0) {
            if (!node) say(c, c->serial, "error", "no camd.library", 1);
            else if (c->tool == &tools[0]) list(c);
            else if (c->tool == &tools[2]) {
                mcp_writer w;
                mcp_w_init(&w, c->buf, c->cap);
                mcp_w_obj(&w); mcp_w_key(&w, "waiting"); mcp_w_int(&w, n); mcp_w_obj_end(&w);
                answer(c, c->serial, &w, 0);
            }
            else {
                int64_t ms = number(c, "ms", 1);
                /* nothing yet, said in time, is better than no answer */
                if (c->left_ms && ms > c->left_ms - c->left_ms / 8) ms = c->left_ms - c->left_ms / 8;
                for (i = 0; i < NCALLS && wt[i].c; i++) ;       /* as many as there are calls */
                wt[i].c = c; wt[i].serial = c->serial; wt[i].until = now() + (uint32_t)ms;
                n++;
            }
        }
        while (node && GetMidi(node, &m))
            for (i = 0; i < NCALLS; i++)
                if (wt[i].c && m.mm_Msg >> 28 == 9) {
                    char t[40], *e = t;
                    static const char a[] = "note ", b[] = " velocity ";
                    int k;
                    for (k = 0; a[k]; k++) *e++ = a[k];
                    e = digits(e, m.mm_Data1);
                    for (k = 0; b[k]; k++) *e++ = b[k];
                    e = digits(e, m.mm_Data2);
                    *e = 0;
                    say(wt[i].c, wt[i].serial, "event", t, 0);
                    wt[i].c = 0; n--;
                }
        for (i = 0; i < NCALLS; i++)
            if (wt[i].c) {
                int wanted = api->wanted(wt[i].c, wt[i].serial);
                if (!wanted || stopping || (int32_t)(now() - wt[i].until) >= 0) {
                    if (!wanted) counts[0]++;
                    say(wt[i].c, wt[i].serial, "event", "none", 0);
                    wt[i].c = 0; n--;
                }
            }
        counts[2] = n;
        if (stopping && api->close(session, gen)) break;
        /* One timer, for the earliest deadline: that a call is not wanted any more comes as a
         * signal and is not looked for. */
        if (armed) { if (!CheckIO((struct IORequest *)tr)) AbortIO((struct IORequest *)tr); WaitIO((struct IORequest *)tr); armed = 0; }
        if (n) {
            long left = 0x7FFFFFFF, l;
            for (i = 0; i < NCALLS; i++)
                if (wt[i].c && (l = (long)(int32_t)(wt[i].until - now())) < left) left = l;
            if (left < 1) left = 1;
            tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = left / 1000; tr->tr_time.tv_micro = left % 1000 * 1000 + 1;
            SetSignal(0, 1UL << tp->mp_SigBit);
            SendIO((struct IORequest *)tr); armed = 1;
        }
        Wait(1UL << sig | 1UL << msig | (armed ? 1UL << tp->mp_SigBit : 0));
    }
    if (armed) { AbortIO((struct IORequest *)tr); WaitIO((struct IORequest *)tr); }
    if (link) RemoveMidiLink(link);
    if (node) DeleteMidi(node);
    if (CamdBase) CloseLibrary(CamdBase);
    CloseDevice((struct IORequest *)tr);
    DeleteIORequest((struct IORequest *)tr);
    DeleteMsgPort(tp);
    FreeSignal(msig);
    end(sig);
}

PROVIDER(camd_provider, tools, 3)
