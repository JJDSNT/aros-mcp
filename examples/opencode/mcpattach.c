/* mcpattach - the OpenCode pilot's bridge on AROS (O3): attaches explicitly selected tools of a
 * native aros-mcp endpoint to an OpenCode engine, through the engine's client-MCP WebSocket. The
 * engine calls them; this program calls the native endpoint through mcp.library over loopback.
 * Nothing dials into AROS. A pilot example, not part of mcp.library; the engine's attachment route
 * is experimental upstream.
 *
 * Tasks. The main task runs the Zune window (or, with NOGUI, the same loop without one) and does
 * nothing that waits on the network: it receives the bridge's events from a ring (copied by the
 * net task, signalled) and turns buttons into commands (oca_bridge_cancel, _drop, _quit), which
 * only set a flag and wake the net task. The net task (a process of its own) runs oca_bridge_run:
 * the WebSocket, the protocol, the reconnects, the log. Each of OCA_SLOTS workers runs native calls
 * with its own mcp.library call. A 100 ms timer in the main task measures the longest gap between
 * its iterations, reported in the log: evidence that the window was never blocked.
 *
 * ENGINE/A,PORT/N/A,TOOLS/K/A,NAME/K,DIR/K,PASSWORD/K,NATIVE/K,NPORT/N,ERA/K,TIMEOUT/N,LOG/K,CMD/K,
 * SECONDS/N,NOGUI/S
 *   PASSWORD: else ENV:OPENCODE_PASSWORD. NATIVE: default 127.0.0.1, NPORT 8765. ERA: legacy
 *   (default, the engine's era), auto or modern. LOG: the event log (default T:mcpattach.log).
 *   CMD: a file polled every 100 ms for test automation ("cancel N", "cancelsel", "drop", "quit"),
 *   doing exactly what the buttons do. SECONDS: quit after that long. */
#define MCP_VIA_LIB
#include "oca_bridge.h"
#include "../../src/lib/mcplib_priv.h"
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <libraries/mui.h>
#include <proto/alib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = "\0$VER: mcpattach 0.1 (06.12.2026)";

struct Library *McpLibBase;
struct Library *MUIMasterBase;

#define RING 64
#define LINE 200
#define CALLS 200

struct ev { int kind, slot, outcome, effect, delivered; unsigned gen; char text[LINE]; };

static struct {
    struct SignalSemaphore sem;
    struct ev ring[RING];
    int head, tail, lost;
    struct Task *ui;
    BYTE sig;
    BPTR log;
    struct Task *net;
    volatile int net_done;
    BYTE done_sig;
} G;

static oca_bridge *B;
static oca_cfg CFG;

static void logline(const char *s)
{
    if (G.log) { Write(G.log, (APTR)s, strlen(s)); Write(G.log, "\n", 1); }
}

/* In the net task: format, log, queue for the window, signal it. */
static void event(void *ctx, const oca_event *e)
{
    static const char *const kinds[] = { "state", "catalog", "call", "end", "note" };
    char line[LINE + 120];
    struct ev *q;
    (void)ctx;
    if (e->kind == OCA_EV_END)
        snprintf(line, sizeof line, "{\"ev\":\"end\",\"gen\":%u,\"slot\":%d,\"outcome\":\"%s\",\"effect\":\"%s\",\"delivered\":%d,\"ms\":%lu,"
                 "\"tool\":\"%s\",\"id\":\"%s\"%s%s%s}", e->gen, e->slot, oca_outcome_name(e->outcome),
                 e->effect == OCA_F_NONE ? "none" : e->effect == OCA_F_UNKNOWN ? "unknown" : "done", e->delivered, (unsigned long)e->ms,
                 e->tool ? e->tool : "", e->id ? e->id : "", e->text ? ",\"text\":\"" : "", e->text ? e->text : "", e->text ? "\"" : "");
    else if (e->kind == OCA_EV_CATALOG)
        snprintf(line, sizeof line, "{\"ev\":\"catalog\",\"gen\":%u,\"bytes\":%lu}", e->gen, (unsigned long)strlen(e->text ? e->text : ""));
    else
        snprintf(line, sizeof line, "{\"ev\":\"%s\",\"gen\":%u,\"slot\":%d%s%s%s%s%s%s}", kinds[e->kind], e->gen, e->slot,
                 e->tool ? ",\"tool\":\"" : "", e->tool ? e->tool : "", e->tool ? "\"" : "",
                 e->text ? ",\"text\":\"" : "", e->text ? e->text : "", e->text ? "\"" : "");
    ObtainSemaphore(&G.sem);
    logline(line);
    if ((G.head + 1) % RING == G.tail) G.lost++;
    else {
        q = &G.ring[G.head];
        q->kind = e->kind; q->slot = e->slot; q->gen = e->gen;
        q->outcome = e->outcome; q->effect = e->effect; q->delivered = e->delivered;
        if (e->kind == OCA_EV_CALL)
            snprintf(q->text, LINE, "#%s %s (slot %d)%s%s", e->id ? e->id : "?", e->tool ? e->tool : "?", e->slot,
                     e->session && *e->session ? " session " : "", e->session && *e->session ? e->session : "");
        else if (e->kind == OCA_EV_END)
            snprintf(q->text, LINE, "#%s %s: %s, effect %s, %s, %lu ms", e->id ? e->id : "?", e->tool ? e->tool : "?",
                     oca_outcome_name(e->outcome), e->effect == OCA_F_NONE ? "none" : e->effect == OCA_F_UNKNOWN ? "UNKNOWN" : "done",
                     e->delivered ? "answered" : e->text ? e->text : "not answered", (unsigned long)e->ms);
        else if (e->kind == OCA_EV_CATALOG) {
            int i, n = 0;
            q->text[0] = 0;
            for (i = 0; i < B->core.ntools; i++) n += snprintf(q->text + n, (size_t)(LINE - n > 0 ? LINE - n : 0), "%s%s", i ? ", " : "", B->core.names[i]);
        } else snprintf(q->text, LINE, "%s", e->text ? e->text : "");
        G.head = (G.head + 1) % RING;
    }
    ReleaseSemaphore(&G.sem);
    Signal(G.ui, 1UL << G.sig);
}

/* The net task. It leaves under Forbid() so the code is not unloaded before it is gone. */
static void net_entry(void)
{
    oca_bridge_run(B, &CFG);
    Forbid();
    G.net_done = 1;
    Signal(G.ui, 1UL << G.done_sig);
}

static ULONG addr(const char *s)
{
    unsigned a, b, c, d;
    if (!s || sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    return (ULONG)a << 24 | (ULONG)b << 16 | (ULONG)c << 8 | d;
}

enum { ID_CANCEL = 1, ID_DROP, ID_QUIT };

int main(void)
{
    enum { A_ENGINE, A_PORT, A_TOOLS, A_NAME, A_DIR, A_PASSWORD, A_NATIVE, A_NPORT, A_ERA, A_TIMEOUT, A_LOG, A_CMD, A_SECONDS, A_NOGUI, A_N };
    IPTR a[A_N] = { 0 };
    struct RDArgs *rd;
    char pw[128], line[LINE + 40];
    Object *app = NULL, *win = NULL, *state = NULL, *tools = NULL, *list = NULL, *bcancel = NULL, *bdrop = NULL, *bquit = NULL;
    struct MsgPort *tport = NULL;
    struct timerequest *treq = NULL;
    int running = 1, quitting = 0, rc = 0, i, ncalls = 0;
    int pos_of[OCA_SLOTS], slot_of[CALLS];
    ULONG sigs = 0, maxgap = 0, ticks = 0, t0, last;
    struct timeval tv;
    struct Device *TimerBase = NULL;

    if (!(rd = ReadArgs("ENGINE/A,PORT/N/A,TOOLS/K/A,NAME/K,DIR/K,PASSWORD/K,NATIVE/K,NPORT/N,ERA/K,TIMEOUT/N,LOG/K,CMD/K,SECONDS/N,NOGUI/S",
                        a, NULL))) {
        PrintFault(IoErr(), "mcpattach");
        return 20;
    }
    memset(&CFG, 0, sizeof CFG);
    CFG.engine_ip = addr((char *)a[A_ENGINE]);
    CFG.engine_port = (uint16_t)*(LONG *)a[A_PORT];
    CFG.tools = (char *)a[A_TOOLS];
    CFG.name = a[A_NAME] ? (char *)a[A_NAME] : "aros";
    CFG.dir = (char *)a[A_DIR];
    if (a[A_PASSWORD]) CFG.password = (char *)a[A_PASSWORD];
    else if (GetVar("OPENCODE_PASSWORD", pw, sizeof pw, 0) > 0) CFG.password = pw;
    CFG.native_ip = a[A_NATIVE] ? addr((char *)a[A_NATIVE]) : 0x7F000001UL;
    CFG.native_port = a[A_NPORT] ? (uint16_t)*(LONG *)a[A_NPORT] : 8765;
    CFG.native_path = "/mcp";
    CFG.era = !a[A_ERA] ? 2 : !strcmp((char *)a[A_ERA], "auto") ? 0 : !strcmp((char *)a[A_ERA], "modern") ? 1 : 2;
    CFG.call_timeout_ms = a[A_TIMEOUT] ? *(LONG *)a[A_TIMEOUT] : 35000;
    CFG.event = event;
    if (!CFG.engine_ip) { Printf("mcpattach: ENGINE must be an IPv4 address\n"); FreeArgs(rd); return 20; }

    memset(&G, 0, sizeof G);
    InitSemaphore(&G.sem);
    G.ui = FindTask(NULL);
    G.sig = AllocSignal(-1);
    G.done_sig = AllocSignal(-1);
    for (i = 0; i < OCA_SLOTS; i++) pos_of[i] = -1;
    if (G.sig < 0 || G.done_sig < 0 || !(McpLibBase = OpenLibrary("mcp.library", 0))) { Printf("mcpattach: no mcp.library or signals\n"); rc = 20; goto out; }
    if (!(G.log = Open(a[A_LOG] ? (CONST_STRPTR)a[A_LOG] : (CONST_STRPTR)"T:mcpattach.log", MODE_NEWFILE))) { Printf("mcpattach: cannot open the log\n"); rc = 20; goto out; }
    if (!(B = AllocVec(sizeof *B, MEMF_ANY | MEMF_CLEAR))) { rc = 20; goto out; }
    tport = CreateMsgPort();
    treq = tport ? (struct timerequest *)CreateIORequest(tport, sizeof *treq) : NULL;
    if (!treq || OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)treq, 0)) { treq = NULL; rc = 20; goto out; }
    TimerBase = treq->tr_node.io_Device;

    if (!a[A_NOGUI]) {
        if (!(MUIMasterBase = OpenLibrary("muimaster.library", 0))) { Printf("mcpattach: no muimaster.library\n"); rc = 20; goto out; }
        app = ApplicationObject,
            MUIA_Application_Title, (IPTR)"OpenCode bridge",
            MUIA_Application_Base, (IPTR)"MCPATTACH",
            MUIA_Application_Description, (IPTR)"Attaches selected aros-mcp tools to an OpenCode engine",
            SubWindow, (IPTR)(win = WindowObject,
                MUIA_Window_Title, (IPTR)"OpenCode bridge (pilot)",
                MUIA_Window_Width, MUIV_Window_Width_Visible(60),
                MUIA_Window_Height, MUIV_Window_Height_Visible(40),
                WindowContents, (IPTR)(VGroup,
                    Child, (IPTR)(state = TextObject, TextFrame, MUIA_Text_Contents, (IPTR)"starting", End),
                    Child, (IPTR)(tools = TextObject, TextFrame, MUIA_Text_Contents, (IPTR)"tools: -", End),
                    Child, (IPTR)(ListviewObject, MUIA_Listview_List, (IPTR)(list = ListObject, InputListFrame,
                        MUIA_List_ConstructHook, MUIV_List_ConstructHook_String,
                        MUIA_List_DestructHook, MUIV_List_DestructHook_String, End), End),
                    Child, (IPTR)(HGroup,
                        Child, (IPTR)(bcancel = SimpleButton("_Cancel selected call")),
                        Child, (IPTR)(bdrop = SimpleButton("_Reconnect")),
                        Child, (IPTR)(bquit = SimpleButton("_Quit")),
                    End),
                End),
            End),
        End;
        if (!app) { Printf("mcpattach: no window\n"); rc = 20; goto out; }
        DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_QUIT);
        DoMethod(bcancel, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CANCEL);
        DoMethod(bdrop, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_DROP);
        DoMethod(bquit, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_QUIT);
        set(win, MUIA_Window_Open, TRUE);
    }

    {
        struct TagItem tags[] = { { NP_Entry, (IPTR)net_entry }, { NP_Name, (IPTR)"mcpattach net" },
                                  { NP_StackSize, 65536 }, { TAG_DONE, 0 } };
        if (!(G.net = (struct Task *)CreateNewProc(tags))) { Printf("mcpattach: no net process\n"); rc = 20; goto out; }
    }

    treq->tr_node.io_Command = TR_ADDREQUEST;
    treq->tr_time.tv_secs = 0;
    treq->tr_time.tv_micro = 100000;
    SendIO((struct IORequest *)treq);
    GetSysTime(&tv);
    t0 = last = (ULONG)(tv.tv_secs * 1000 + tv.tv_micro / 1000);

    while (running) {
        ULONG id = app ? (ULONG)DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs) : 0, got;
        int cmd = 0, cmdslot = -1;
        if (id == ID_QUIT || id == (ULONG)MUIV_Application_ReturnID_Quit) cmd = ID_QUIT;
        else if (id == ID_CANCEL || id == ID_DROP) cmd = (int)id;
        if (!cmd) {
            got = Wait((app ? sigs : 0) | 1UL << G.sig | 1UL << G.done_sig | 1UL << tport->mp_SigBit | SIGBREAKF_CTRL_C);
            if (got & SIGBREAKF_CTRL_C) cmd = ID_QUIT;
            if (got & 1UL << tport->mp_SigBit) {
                ULONG now;
                WaitIO((struct IORequest *)treq);
                GetSysTime(&tv);
                now = (ULONG)(tv.tv_secs * 1000 + tv.tv_micro / 1000);
                if (now - last > maxgap) maxgap = now - last;
                last = now;
                ticks++;
                if (ticks % 50 == 0) {           /* every ~5 s: the window's own evidence */
                    snprintf(line, sizeof line, "{\"ev\":\"ui\",\"ticks\":%lu,\"max_gap_ms\":%lu}", (unsigned long)ticks, (unsigned long)maxgap);
                    ObtainSemaphore(&G.sem); logline(line); ReleaseSemaphore(&G.sem);
                }
                if (a[A_SECONDS] && now - t0 >= (ULONG)*(LONG *)a[A_SECONDS] * 1000) cmd = ID_QUIT;
                if (a[A_CMD]) {                  /* test automation: the buttons' own commands */
                    BPTR f = Open((CONST_STRPTR)a[A_CMD], MODE_OLDFILE);
                    if (f) {
                        char buf[64];
                        LONG n = Read(f, buf, sizeof buf - 1);
                        Close(f);
                        DeleteFile((CONST_STRPTR)a[A_CMD]);
                        if (n > 0) {
                            buf[n] = 0;
                            if (sscanf(buf, "cancel %d", &cmdslot) == 1) cmd = ID_CANCEL;
                            else if (!strncmp(buf, "cancelsel", 9)) cmd = ID_CANCEL;
                            else if (!strncmp(buf, "drop", 4)) cmd = ID_DROP;
                            else if (!strncmp(buf, "quit", 4)) cmd = ID_QUIT;
                        }
                    }
                }
                treq->tr_node.io_Command = TR_ADDREQUEST;
                treq->tr_time.tv_secs = 0;
                treq->tr_time.tv_micro = 100000;
                SendIO((struct IORequest *)treq);
            }
            if (got & 1UL << G.done_sig) running = 0;
        }
        for (;;) {                              /* the bridge's events into the window */
            struct ev e;
            ObtainSemaphore(&G.sem);
            if (G.tail == G.head) { ReleaseSemaphore(&G.sem); break; }
            e = G.ring[G.tail];
            G.tail = (G.tail + 1) % RING;
            ReleaseSemaphore(&G.sem);
            if (!app) continue;
            if (e.kind == OCA_EV_STATE) set(state, MUIA_Text_Contents, (IPTR)e.text);
            else if (e.kind == OCA_EV_CATALOG) { snprintf(line, sizeof line, "tools: %s", e.text); set(tools, MUIA_Text_Contents, (IPTR)line); }
            else if (e.kind == OCA_EV_CALL || e.kind == OCA_EV_END) {
                if (e.kind == OCA_EV_END && e.slot >= 0 && e.slot < OCA_SLOTS && pos_of[e.slot] >= 0) {
                    DoMethod(list, MUIM_List_Remove, pos_of[e.slot]);
                    DoMethod(list, MUIM_List_InsertSingle, (IPTR)e.text, pos_of[e.slot]);
                    slot_of[pos_of[e.slot]] = -1;
                    pos_of[e.slot] = -1;
                } else if (e.kind == OCA_EV_CALL) {
                    if (ncalls >= CALLS) { DoMethod(list, MUIM_List_Clear); ncalls = 0; for (i = 0; i < OCA_SLOTS; i++) pos_of[i] = -1; }
                    DoMethod(list, MUIM_List_InsertSingle, (IPTR)e.text, MUIV_List_Insert_Bottom);
                    slot_of[ncalls] = e.slot;
                    if (e.slot >= 0 && e.slot < OCA_SLOTS) pos_of[e.slot] = ncalls;
                    set(list, MUIA_List_Active, ncalls);
                    ncalls++;
                }
            }
        }
        if (cmd == ID_CANCEL) {                 /* a running call: the selected one, or the slot named */
            if (cmdslot < 0 && app) {
                LONG act = (LONG)XGET(list, MUIA_List_Active);
                if (act >= 0 && act < ncalls) cmdslot = slot_of[act];
            }
            if (cmdslot < 0) for (i = 0; i < OCA_SLOTS; i++) if (pos_of[i] >= 0) cmdslot = i;
            if (cmdslot >= 0) oca_bridge_cancel(B, cmdslot);
        } else if (cmd == ID_DROP) oca_bridge_drop(B);
        else if (cmd == ID_QUIT && !quitting) {
            quitting = 1;
            if (app) set(state, MUIA_Text_Contents, (IPTR)"stopping");
            oca_bridge_quit(B);                 /* the net task ends; done_sig ends this loop */
        }
    }
    snprintf(line, sizeof line, "{\"ev\":\"ui\",\"ticks\":%lu,\"max_gap_ms\":%lu,\"final\":1,\"lost_events\":%d,\"calls\":%lu,\"answered\":%lu,"
             "\"cancelled\":%lu,\"undeliverable\":%lu,\"busy\":%lu,\"connects\":%lu}",
             (unsigned long)ticks, (unsigned long)maxgap, G.lost, B->core.calls, B->core.answered, B->core.cancelled, B->core.undeliverable,
             B->core.busy, B->connects);
    logline(line);
out:
    if (G.net && !G.net_done) { if (B) oca_bridge_quit(B); while (!G.net_done) Wait(1UL << G.done_sig); }
    if (treq) { if (!CheckIO((struct IORequest *)treq)) AbortIO((struct IORequest *)treq); WaitIO((struct IORequest *)treq); CloseDevice((struct IORequest *)treq); }
    if (treq) DeleteIORequest((struct IORequest *)treq);
    if (tport) DeleteMsgPort(tport);
    if (app) MUI_DisposeObject(app);
    if (MUIMasterBase) CloseLibrary(MUIMasterBase);
    if (B) FreeVec(B);
    if (G.log) Close(G.log);
    if (McpLibBase) CloseLibrary(McpLibBase);
    if (G.sig >= 0) FreeSignal(G.sig);
    if (G.done_sig >= 0) FreeSignal(G.done_sig);
    FreeArgs(rd);
    return rc;
}
