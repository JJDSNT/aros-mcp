/* twoprov REXXPORT - one endpoint and two providers of unlike domains, each in its own
 * process: CAMD (events that may never come) and ARexx (commands that cannot be taken
 * back). A proof of concept for ADR 011; see README.md. No precedent for tool names. */
#include "../../../src/net/mcp_loop.h"
#include "../../../src/core/mcp_host.h"
#include <dos/dostags.h>
#include <exec/memory.h>
#include <midi/camd.h>
#include <rexx/storage.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/camd.h>
#include <proto/rexxsyslib.h>
#include <devices/timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *CamdBase;
struct RxsLib *RexxSysBase;

enum { CAMD, REXX, NPROV };
#define NCALLS 3
#define BUF 1024

typedef struct {
    mcp_session s;
    mcp_pcall calls[NCALLS];
    char buf[NCALLS][BUF];
    struct Task *volatile task;
    volatile ULONG mask;
    uint64_t gen;
    volatile int running;
} prov;

static prov pr[NPROV];
static mcp_session *sessions[NPROV] = { &pr[CAMD].s, &pr[REXX].s };
static volatile int stopping;
static const char *rexx_port = "TWOHOST";

static mcp_node sn[3][48];
static mcp_tool camd_tools[2] = {
    { "midi_clusters", NULL, "The CAMD clusters that exist now.", "{\"type\":\"object\",\"properties\":{\"offset\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":100000}},\"additionalProperties\":false}", sn[0], 48, 1, 1, NULL, NULL, { 0, 0, 0 } },
    { "midi_wait", NULL, "Waits for the next note of the cluster test.in.0; gives up after ms.",
      "{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":600000}},\"required\":[\"ms\"],\"additionalProperties\":false}",
      sn[1], 48, 1, 1, NULL, NULL, { 0, 0, 0 } },
};
/* The commands are listed here and nowhere else: no text of a client reaches the port. */
static const struct { const char *name, *text; } commands[] = {
    { "VERSION", "VERSION" }, { "SLOW", "SLOW" }, { "KEEP", "KEEP" }, { "DIE", "DIE" }, { "NOSUCH", "NOSUCH" },
    { "HOSTNAME", "QUERY HOSTNAME" },           /* AROSTCP, whose port also takes KILL */
    { "BAD", "QUERY NOSUCH" },
};
#define NCOMMANDS ((int)(sizeof commands / sizeof commands[0]))
static mcp_tool rexx_tools[1] = {
    { "app_command", NULL, "Sends one of a few described commands to one ARexx port.",
      "{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"enum\":[\"VERSION\",\"SLOW\",\"KEEP\",\"DIE\",\"NOSUCH\",\"HOSTNAME\",\"BAD\"]}},\"required\":[\"command\"],\"additionalProperties\":false}",
      sn[2], 48, 0, 1, NULL, NULL, { 0, 0, 0 } },
};

/* Forbid: the task may only be signalled while it exists. */
static void wake(void *v)
{
    prov *p = v;
    Forbid();
    if (p->task) Signal(p->task, p->mask);
    Permit();
}

static void answer(mcp_pcall *c, uint64_t serial, mcp_writer *w, int err)
{
    if (w->err) {                   /* said, and not left empty */
        static const char full[] = "{\"error\":\"the answer does not fit\"}";
        memcpy(c->buf, full, sizeof full - 1);
        w->len = sizeof full - 1;
    }
    int d = mcp_prov_answer(c, serial, w->len, err || w->err);
    if (!d) printf("  answer to a call nobody waits for\n");
}

static void say(mcp_pcall *c, uint64_t serial, const char *key, const char *text, int err)
{
    mcp_writer w;
    mcp_w_init(&w, c->buf, c->cap);
    mcp_w_obj(&w);
    mcp_w_key(&w, key);
    mcp_w_latin1(&w, text, strlen(text));
    mcp_w_obj_end(&w);
    answer(c, serial, &w, err);
}

/* ---- CAMD ---- */
typedef struct { mcp_pcall *c; uint64_t serial; uint32_t until; } waiter;

static void camd_provider(void)
{
    prov *p = &pr[CAMD];
    BYTE sig = AllocSignal(-1), msig = AllocSignal(-1);
    struct MsgPort *tp = CreateMsgPort();
    struct timerequest *tr = (struct timerequest *)CreateIORequest(tp, sizeof *tr);
    struct MidiNode *node;
    struct MidiLink *link = NULL;
    waiter wt[NCALLS];
    int i, n = 0, armed = 0;
    mcp_pcall *c;
    MidiMsg m;
    struct TagItem nt[] = { { MIDI_MsgQueue, 64 }, { MIDI_RecvSignal, msig }, { TAG_DONE, 0 } };
    struct TagItem lt[] = { { MLINK_Location, (IPTR)"test.in.0" }, { TAG_DONE, 0 } };

    OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)tr, 0);
    node = CreateMidiA(nt);
    if (node) link = AddMidiLinkA(node, MLTYPE_Receiver, lt);
    memset(wt, 0, sizeof wt);
    p->mask = 1UL << sig;
    Forbid(); p->task = FindTask(NULL); Permit();
    for (;;) {
        while ((c = mcp_prov_take(&p->s, p->gen)) != NULL) {
            if (c->tool == &camd_tools[0]) {
                struct MidiCluster *cl = NULL;
                mcp_writer w;
                APTR lock;
                mcp_node nodes[16];
                mcp_doc d;
                int64_t offset = 0, i64 = 0;
                int v;
                if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0 && (v = mcp_json_get(&d, 0, "offset")) >= 0) mcp_json_int(&d, v, &offset);
                mcp_w_init(&w, c->buf, c->cap);
                mcp_w_obj(&w); mcp_w_key(&w, "clusters"); mcp_w_arr(&w);
                lock = LockCAMD(CD_Linkages);
                while ((cl = NextCluster(cl)) != NULL) {
                    const char *s = (const char *)cl->mcl_Node.ln_Name;
                    if (i64++ >= offset && i64 <= offset + 8) mcp_w_latin1(&w, s ? s : "", s ? strlen(s) : 0);
                }
                UnlockCAMD(lock);
                mcp_w_arr_end(&w); mcp_w_key(&w, "total"); mcp_w_int(&w, i64); mcp_w_obj_end(&w);
                answer(c, c->serial, &w, 0);
            } else {
                mcp_node nodes[16];
                mcp_doc d;
                int64_t ms = 1;
                int v;
                if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0 && (v = mcp_json_get(&d, 0, "ms")) >= 0) mcp_json_int(&d, v, &ms);
                for (i = 0; i < NCALLS && wt[i].c; i++) ;       /* as many as there are calls */
                wt[i].c = c; wt[i].serial = c->serial; wt[i].until = plat_ms() + (uint32_t)ms;
                n++;
            }
        }
        while (node && GetMidi(node, &m))
            for (i = 0; i < NCALLS; i++)
                if (wt[i].c && m.mm_Msg >> 28 == 9) {
                    char t[40];
                    snprintf(t, sizeof t, "note %d velocity %d", (int)m.mm_Data1, (int)m.mm_Data2);
                    say(wt[i].c, wt[i].serial, "event", t, 0);
                    wt[i].c = NULL; n--;
                }
        for (i = 0; i < NCALLS; i++)
            if (wt[i].c) {
                int wanted = mcp_prov_wanted(wt[i].c, wt[i].serial);
                if (!wanted || stopping || (int32_t)(plat_ms() - wt[i].until) >= 0) {
                    if (!wanted) printf("  camd: stopped waiting for a cancelled call\n");
                    say(wt[i].c, wt[i].serial, "event", "none", 0);
                    wt[i].c = NULL; n--;
                }
            }
        if (stopping && mcp_prov_close(&p->s, p->gen)) break;
        if (n && !armed) {
            tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = 0; tr->tr_time.tv_micro = 100000;
            SendIO((struct IORequest *)tr); armed = 1;
        }
        Wait(1UL << sig | 1UL << msig | (armed ? 1UL << tp->mp_SigBit : 0));
        if (armed && GetMsg(tp)) armed = 0;
    }
    if (armed) { AbortIO((struct IORequest *)tr); WaitIO((struct IORequest *)tr); }
    if (link) RemoveMidiLink(link);
    if (node) DeleteMidi(node);
    CloseDevice((struct IORequest *)tr);
    DeleteIORequest((struct IORequest *)tr);
    DeleteMsgPort(tp);
    FreeSignal(msig);
    Forbid(); p->task = NULL; FreeSignal(sig); p->running = 0;
}

/* ---- ARexx ---- */
typedef struct { struct RexxMsg *m; mcp_pcall *c; uint64_t serial; } cmd;

static int send_command(struct MsgPort *reply, cmd *k, const char *text)
{
    struct MsgPort *host;
    k->m = CreateRexxMsg(reply, NULL, NULL);
    if (!k->m) return 0;
    k->m->rm_Args[0] = (IPTR)CreateArgstring((STRPTR)text, strlen(text));
    k->m->rm_Action = RXCOMM | 1 << RXFB_RESULT;
    Forbid();
    host = k->m->rm_Args[0] ? FindPort((CONST_STRPTR)rexx_port) : NULL;
    if (host) PutMsg(host, &k->m->rm_Node);
    Permit();
    if (host) return 1;
    if (k->m->rm_Args[0]) DeleteArgstring((UBYTE *)k->m->rm_Args[0]);
    DeleteRexxMsg(k->m);
    k->m = NULL;
    return 0;
}

static void rexx_provider(void)
{
    prov *p = &pr[REXX];
    BYTE sig = AllocSignal(-1);
    struct MsgPort *reply = CreateMsgPort();
    struct Message *msg;
    cmd k[NCALLS];
    mcp_pcall *c;
    int i, out = 0, said = 0;
    memset(k, 0, sizeof k);
    p->mask = 1UL << sig;
    Forbid(); p->task = FindTask(NULL); Permit();
    for (;;) {
        while ((c = mcp_prov_take(&p->s, p->gen)) != NULL) {
            mcp_node nodes[16];
            mcp_doc d;
            int v = -1, n;
            for (i = 0; i < NCALLS && k[i].c; i++) ;
            k[i].c = c; k[i].serial = c->serial;
            if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0) v = mcp_json_get(&d, 0, "command");
            for (n = 0; n < NCOMMANDS && (v < 0 || !mcp_json_str_eq(&d, v, commands[n].name, strlen(commands[n].name))); n++) ;
            if (n < NCOMMANDS && send_command(reply, &k[i], commands[n].text)) { out++; continue; }
            say(c, c->serial, "error", n < NCOMMANDS ? "the application is not there" : "not a described command", 1);
            k[i].c = NULL;
        }
        /* The message, its strings and this port belong to the application until it replies:
         * nothing of them goes before, whether anybody still waits for the answer or not. */
        while ((msg = GetMsg(reply)) != NULL)
            for (i = 0; i < NCALLS; i++)
                if (k[i].m && (struct Message *)k[i].m == msg) {
                    char t[200];
                    LONG rc = k[i].m->rm_Result1;
                    UBYTE *r2 = (UBYTE *)k[i].m->rm_Result2;
                    if (rc) snprintf(t, sizeof t, "return code %ld", (long)rc);
                    else snprintf(t, sizeof t, "%s", r2 ? (char *)r2 : "");
                    if (!rc && r2) DeleteArgstring(r2);
                    DeleteArgstring((UBYTE *)k[i].m->rm_Args[0]);
                    DeleteRexxMsg(k[i].m);
                    say(k[i].c, k[i].serial, rc ? "error" : "result", t, rc != 0);
                    k[i].m = NULL; k[i].c = NULL; out--;
                }
        if (stopping) {
            if (mcp_prov_close(&p->s, p->gen)) break;
            if (!said) { printf("  rexx: cannot end, the application has %d message(s)\n", out); said = 1; }
        }
        Wait(1UL << sig | 1UL << reply->mp_SigBit);
    }
    DeleteMsgPort(reply);
    Forbid(); p->task = NULL; FreeSignal(sig); p->running = 0;
}

/* ---- endpoint ---- */
static mcp_account accounts[2] = { { 8192, 4096, 4096, 0, 0, 0, 0 }, { 8192, 4096, 4096, 0, 0, 0, 0 } };
static mcp_ledger ledger = { 8192, 8192, 0, 0, accounts, 2 };
static mcp_host host;
static mcp_loop *loop;
static plat net;

static int assign(void *ctx, const mcp_session *s, const void *ev) { (void)ctx; (void)ev; return s == &pr[REXX].s; }

static void start(int i, void (*entry)(void), const char *name)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)entry }, { NP_Name, (IPTR)name }, { NP_StackSize, 24576 }, { TAG_DONE, 0 } };
    const char *e = mcp_host_open(&host, &pr[i].s, NULL);
    printf("open %s: %s\n", name, e ? e : "ok");
    if (e) return;
    pr[i].gen = pr[i].s.gen;
    pr[i].running = 1;
    if (!CreateNewProc(t)) { pr[i].running = 0; mcp_prov_gone(&pr[i].s, 1); }
}

static void ready(void *v)
{
    (void)v;
    if (CamdBase) start(CAMD, camd_provider, "twoprov camd");
    if (RexxSysBase) start(REXX, rexx_provider, "twoprov rexx");
}

static mcp_tool *table[1];
static mcp_server srv = { "twoprov", "0", NULL, table, 1, 0, NULL, 0, NULL };

int main(int argc, char **argv)
{
    static const char *hosts[] = { "127.0.0.1:8768", NULL };
    mcp_loop_config cfg = { 0x7F000001u, 8768, { "/mcp", NULL, hosts, 0 }, 5000, 4000, 5000, 0, 0 };
    void *mem;
    int i, k, rc, waited;
    if (argc > 1) rexx_port = argv[1];
    setvbuf(stdout, NULL, _IONBF, 0);
    CamdBase = OpenLibrary((CONST_STRPTR)"camd.library", 36);
    RexxSysBase = (struct RxsLib *)OpenLibrary((CONST_STRPTR)"rexxsyslib.library", 0);
    mem = AllocVec(mcp_loop_size(&mcp_profile_default), MEMF_ANY);
    if (!mem || !plat_init(&net)) return 20;
    if (mcp_loop_init(mem, mcp_loop_size(&mcp_profile_default), &mcp_profile_default, &cfg, &srv, &loop)) return 20;
    for (i = 0; i < NPROV; i++) {
        for (k = 0; k < NCALLS; k++) { pr[i].calls[k].buf = pr[i].buf[k]; pr[i].calls[k].cap = BUF; }
        pr[i].s.name = i ? "rexx" : "camd"; pr[i].s.ledger = &ledger; pr[i].s.block = 4000; pr[i].s.calls = pr[i].calls; pr[i].s.ncalls = NCALLS;
        pr[i].s.max_quarantine = 2; pr[i].s.max_failures = 3; pr[i].s.wake = wake; pr[i].s.wake_ctx = &pr[i];
        pr[i].s.tools = i ? rexx_tools : camd_tools; pr[i].s.ntools = i ? 1 : 2;
    }
    mcp_host_init(&host, &srv, sessions, NPROV, &loop->pool);
    host.page = mcp_profile_default.out - MCP_LIST_HEAD;
    host.assign = assign;
    rc = mcp_loop_run(loop, &net, ready, NULL);
    printf("loop ended rc %d: done %lu cancelled %lu timeout %lu; camd lent %d failures %d, rexx lent %d quarantined %d failures %d\n", rc, loop->n_done, loop->n_cancelled,
           loop->n_timeout, pr[0].s.lent, pr[0].s.failures, pr[1].s.lent, pr[1].s.quarantined, pr[1].s.failures);
    stopping = 1;
    for (i = 0; i < NPROV; i++) wake(&pr[i]);
    /* A provider that cannot end keeps this program, its code and its memory. Ending anyway
     * would let an application write into memory that is somebody else's by then. */
    for (waited = 0; pr[0].running || pr[1].running; waited++) {
        if (waited == 50) printf("waiting for: %s%s\n", pr[0].running ? "camd " : "", pr[1].running ? "rexx" : "");
        Delay(5);
    }
    Delay(5);
    printf("host done %d; strikes camd %d rexx %d\n", mcp_host_done(&host), accounts[0].strikes, accounts[1].strikes);
    plat_done(&net);
    FreeVec(mem);
    if (CamdBase) CloseLibrary(CamdBase);
    if (RexxSysBase) CloseLibrary((struct Library *)RexxSysBase);
    return rc != 0;
}
