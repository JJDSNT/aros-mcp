/* mcpattach - the OpenCode pilot's bridge on AROS (O3): attaches explicitly selected tools of a
 * native aros-mcp endpoint to an OpenCode engine, through the engine's client-MCP WebSocket. The
 * engine calls them; this program calls the native endpoint through mcp.library over loopback.
 * Nothing dials into AROS. A pilot example, not part of mcp.library; the engine's attachment route
 * is experimental upstream.
 *
 * Tasks. The main task runs the Zune window (or, with NOGUI, the same loop without one) and does
 * nothing that waits on the network: oca_front runs the bridge on a process of its own (the
 * WebSocket, the protocol, the reconnects, the log) and hands its events over in a ring with a
 * signal; buttons become commands (cancel, drop, quit), which only set a flag and wake it. The
 * same oca_front serves the OpenCode app's own window (patches/). Each of OCA_SLOTS workers runs native calls
 * with its own mcp.library call. A 100 ms timer in the main task measures the longest gap between
 * its iterations, reported in the log: evidence that the window was never blocked.
 *
 * ENGINE/A,PORT/N,TOOLS/K/A,NAME/K,DIR/K,PASSWORD/K,NATIVE/K,NPORT/N,ERA/K,TIMEOUT/N,LOG/K,CMD/K,
 * SECONDS/N,NOGUI/S,ENGINECA/K,NATIVECA/K,NATIVENAME/K,GATE/S,PAIR/K,TOKENFILE/K,NATIVETOKEN/K
 *   ENGINE: the engine's base URL (http://host:port), or an address with PORT.
 *   PASSWORD: else ENV:OPENCODE_PASSWORD. NATIVE: default 127.0.0.1, NPORT 8765. ERA: legacy
 *   (default, the engine's era), auto or modern. LOG: the event log (default T:mcpattach.log).
 *   CMD: a file polled every 100 ms for test automation ("cancel N", "cancelsel", "drop", "quit"),
 *   doing exactly what the buttons do. SECONDS: quit after that long.
 *   O5.1: ENGINECA: a PEM file of authorities for a wss:// engine (https:// in ENGINE), checked by
 *   curl. NATIVECA: a PEM file; the native endpoint is then spoken to only over TLS, verified
 *   (mcptls.library), against NATIVENAME (default its address). GATE: benches only, each call
 *   waits at the bridge's two gates until "release" in CMD.
 *
 * Exit status: 0 when it ended as asked (SECONDS, the window, Ctrl-C, "quit"); RETURN_ERROR (10)
 * when the bridge stopped by itself for a cause a retry cannot mend (the engine or the native
 * endpoint refused the credentials, a native token or certificate that cannot work, the engine's
 * link that could not be opened); RETURN_FAIL (20) when it could not start. */
#define MCP_VIA_LIB
#include "../../../src/app/mcp_build.h"
#include "oca_front.h"
#include "../../../src/lib/mcplib_priv.h"
#include <devices/timer.h>
#include <dos/dos.h>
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

/* GATE: oca_front holds the workers itself; any function asks for it. */
static void gate_any(void *ctx, int where, int slot) { (void)ctx; (void)where; (void)slot; }

/* A PEM file into memory, at most 64 KB; NULL if not readable. */
static char *slurp(const char *path)
{
    BPTR fh = Open((CONST_STRPTR)path, MODE_OLDFILE);
    char *b = NULL;
    LONG n = 0, k;
    if (!fh) return NULL;
    if ((b = malloc(65537))) {
        while (n < 65536 && (k = Read(fh, b + n, 65536 - n)) > 0) n += k;
        if (n <= 0 || n >= 65536) { free(b); b = NULL; }
        else b[n] = 0;
    }
    Close(fh);
    return b;
}

static const char version[] __attribute__((used)) = MCP_VER("mcpattach 0.2 (06.12.2026)");

struct Library *McpLibBase;
struct Library *MUIMasterBase;

#define LINE 240
#define CALLS 200

static char engine[200];

static ULONG addr(const char *s)
{
    unsigned a, b, c, d;
    if (!s || sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    return (ULONG)a << 24 | (ULONG)b << 16 | (ULONG)c << 8 | d;
}

enum { ID_CANCEL = 1, ID_DROP, ID_QUIT };

/* The port's worker wrapper runs this for its own tasks. PAIR runs curl
 * on the command task, so that task must release its per-task curl base. */
void oc_aros_tls_task_exit(void);

int main(void)
{
    enum { A_ENGINE, A_PORT, A_TOOLS, A_NAME, A_DIR, A_PASSWORD, A_NATIVE, A_NPORT, A_ERA, A_TIMEOUT, A_LOG, A_CMD, A_SECONDS, A_NOGUI, A_ENGINECA, A_NATIVECA, A_NATIVENAME, A_GATE, A_PAIR, A_TOKENFILE, A_NATIVETOKEN, A_N };
    IPTR a[A_N] = { 0 };
    struct RDArgs *rd;
    char pw[OCA_PAIR_TOKEN_MAX], ntoken[260], cwhy[200], line[LINE], *native_ca = NULL;
    Object *app = NULL, *win = NULL, *state = NULL, *tools = NULL, *list = NULL, *bcancel = NULL, *bdrop = NULL, *bquit = NULL;
    struct MsgPort *tport = NULL;
    struct timerequest *treq = NULL;
    int timer_open = 0, timer_pending = 0;
    ULONG seconds = 0;
    int running = 1, quitting = 0, rc = 0, i, ncalls = 0;
    int pos_of[OCA_SLOTS], slot_of[CALLS];
    ULONG sigs = 0, maxgap = 0, ticks = 0, t0, last;
    struct timeval tv;
    struct Device *TimerBase = NULL;
#ifdef MCPATTACH_TEST_TIMER_OPEN_FAILURE
    const ULONG timer_unit = ~(ULONG)0;
#else
    const ULONG timer_unit = UNIT_MICROHZ;
#endif
    oca_cfg cfg;
    oca_front *f = NULL;
    const char *why = NULL;

    if (!(rd = ReadArgs("ENGINE/A,PORT/N,TOOLS/K/A,NAME/K,DIR/K,PASSWORD/K,NATIVE/K,NPORT/N,ERA/K,TIMEOUT/N,LOG/K,CMD/K,SECONDS/N,NOGUI/S,ENGINECA/K,NATIVECA/K,NATIVENAME/K,GATE/S,PAIR/K,TOKENFILE/K,NATIVETOKEN/K",
                        a, NULL))) {
        PrintFault(IoErr(), "mcpattach");
        return 20;
    }
    if (a[A_SECONDS]) seconds = (ULONG)*(LONG *)a[A_SECONDS];
    memset(&cfg, 0, sizeof cfg);
    if (strstr((char *)a[A_ENGINE], "://")) snprintf(engine, sizeof engine, "%s", (char *)a[A_ENGINE]);
    else snprintf(engine, sizeof engine, "http://%s:%ld", (char *)a[A_ENGINE], a[A_PORT] ? (long)*(LONG *)a[A_PORT] : 4096L);
    cfg.engine = engine;
    cfg.tools = (char *)a[A_TOOLS];
    cfg.name = a[A_NAME] ? (char *)a[A_NAME] : "aros";
    cfg.dir = (char *)a[A_DIR];
    pw[0] = ntoken[0] = 0;
    if (a[A_PASSWORD] && (a[A_PAIR] || a[A_TOKENFILE])) { Printf("mcpattach: PASSWORD, or PAIR/TOKENFILE, not both\n"); rc = 20; goto out; }
    if (a[A_PASSWORD]) cfg.password = (char *)a[A_PASSWORD];
    else if (!a[A_PAIR] && !a[A_TOKENFILE] && GetVar("OPENCODE_PASSWORD", pw, sizeof pw, 0) > 0) cfg.password = pw;
    if (a[A_NATIVETOKEN]) {
        if (oca_cred_read((char *)a[A_NATIVETOKEN], ntoken, sizeof ntoken, cwhy, sizeof cwhy)) { Printf("mcpattach: NATIVETOKEN: %s\n", cwhy); rc = 20; goto out; }
        cfg.native_token = ntoken;
    }
    cfg.native_ip = a[A_NATIVE] ? addr((char *)a[A_NATIVE]) : 0x7F000001UL;
    cfg.native_port = a[A_NPORT] ? (uint16_t)*(LONG *)a[A_NPORT] : 8765;
    cfg.native_path = "/mcp";
    cfg.era = !a[A_ERA] ? 2 : !strcmp((char *)a[A_ERA], "auto") ? 0 : !strcmp((char *)a[A_ERA], "modern") ? 1 : 2;
    cfg.call_timeout_ms = a[A_TIMEOUT] ? *(LONG *)a[A_TIMEOUT] : 35000;
    cfg.engine_ca = (char *)a[A_ENGINECA];
    cfg.native_name = (char *)a[A_NATIVENAME];
    if (a[A_NATIVECA] && !(native_ca = slurp((char *)a[A_NATIVECA]))) { Printf("mcpattach: cannot read NATIVECA\n"); rc = 20; goto out; }
    cfg.native_ca = native_ca;
    if (a[A_GATE]) cfg.test_gate = gate_any;

    for (i = 0; i < OCA_SLOTS; i++) pos_of[i] = -1;
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { Printf("mcpattach: no mcp.library\n"); rc = 20; goto out; }
    if (oca_link_global(&why)) { Printf("mcpattach: %s\n", why); rc = 20; goto out; }
    if (a[A_PAIR]) {                            /* before the window: it blocks at most 15 s */
        int pair_rc = oca_link_pair(engine, (char *)a[A_PAIR], cfg.engine_ca, pw, sizeof pw, cwhy, sizeof cwhy);
        oc_aros_tls_task_exit();
        if (pair_rc) { Printf("mcpattach: %s\n", cwhy); rc = 20; goto out; }
        if (a[A_TOKENFILE] && oca_cred_write((char *)a[A_TOKENFILE], pw, cwhy, sizeof cwhy)) { Printf("mcpattach: TOKENFILE: %s\n", cwhy); rc = 20; goto out; }
        Printf(a[A_TOKENFILE] ? "mcpattach: paired; the session token is kept in TOKENFILE\n" : "mcpattach: paired; the session token lasts until this program ends (no TOKENFILE)\n");
        cfg.password = pw;
    } else if (a[A_TOKENFILE]) {
        if (oca_cred_read((char *)a[A_TOKENFILE], pw, sizeof pw, cwhy, sizeof cwhy)) { Printf("mcpattach: TOKENFILE: %s (pair again)\n", cwhy); rc = 20; goto out; }
        cfg.password = pw;
    }
    tport = CreateMsgPort();
    treq = tport ? (struct timerequest *)CreateIORequest(tport, sizeof *treq) : NULL;
    if (!treq || OpenDevice((CONST_STRPTR)"timer.device", timer_unit, (struct IORequest *)treq, 0)) {
        Printf("mcpattach: cannot open timer.device\n");
        rc = 20;
        goto out;
    }
    timer_open = 1;
    TimerBase = treq->tr_node.io_Device;

    if (!a[A_NOGUI]) {
        if (!(MUIMasterBase = OpenLibrary("muimaster.library", 0))) { Printf("mcpattach: no muimaster.library\n"); rc = 20; goto out; }
        app = ApplicationObject,
            MUIA_Application_Title, (IPTR)"OpenCode bridge",
            MUIA_Application_Base, (IPTR)"MCPATTACH",
            MUIA_Application_Description, (IPTR)"Attaches selected aros-mcp tools to an OpenCode engine",
            SubWindow, (IPTR)(win = WindowObject,
                MUIA_Window_Title, (IPTR)"OpenCode bridge",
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

    if (!(f = oca_front_start(&cfg, a[A_LOG] ? (const char *)a[A_LOG] : "T:mcpattach.log", &why))) {
        Printf("mcpattach: %s\n", why);
        rc = 20;
        goto out;
    }

    if (seconds) {
        snprintf(line, sizeof line, "{\"ev\":\"ui-limit\",\"seconds\":%lu}", (unsigned long)seconds);
        oca_front_log(f, line);
    }

    treq->tr_node.io_Command = TR_ADDREQUEST;
    treq->tr_time.tv_secs = 0;
    treq->tr_time.tv_micro = 100000;
    SendIO((struct IORequest *)treq);
    timer_pending = 1;
    GetUpTime(&tv);
    t0 = last = (ULONG)(tv.tv_secs * 1000 + tv.tv_micro / 1000);

    while (running) {
        ULONG id = app ? (ULONG)DoMethod(app, MUIM_Application_NewInput, (IPTR)&sigs) : 0, got;
        int cmd = 0, cmdslot = -1;
        oca_front_ev e;
        if (id == ID_QUIT || id == (ULONG)MUIV_Application_ReturnID_Quit) cmd = ID_QUIT;
        else if (id == ID_CANCEL || id == ID_DROP) cmd = (int)id;
        if (!cmd) {
            got = Wait((app ? sigs : 0) | oca_front_mask(f) | 1UL << tport->mp_SigBit | SIGBREAKF_CTRL_C);
            if (got & SIGBREAKF_CTRL_C) cmd = ID_QUIT;
            if (got & 1UL << tport->mp_SigBit) {
                ULONG now;
                WaitIO((struct IORequest *)treq);
                timer_pending = 0;
                GetUpTime(&tv);
                now = (ULONG)(tv.tv_secs * 1000 + tv.tv_micro / 1000);
                if (now - last > maxgap) maxgap = now - last;
                last = now;
                ticks++;
                if (ticks % 50 == 0) {           /* every ~5 s: the window's own evidence */
                    snprintf(line, sizeof line, "{\"ev\":\"ui\",\"ticks\":%lu,\"max_gap_ms\":%lu}", (unsigned long)ticks, (unsigned long)maxgap);
                    oca_front_log(f, line);
                }
                if (seconds && (now - t0) / 1000 >= seconds) cmd = ID_QUIT;
                if (a[A_CMD]) {                  /* test automation: the buttons' own commands */
                    BPTR cf = Open((CONST_STRPTR)a[A_CMD], MODE_OLDFILE);
                    if (cf) {
                        char buf[64];
                        LONG n = Read(cf, buf, sizeof buf - 1);
                        Close(cf);
                        DeleteFile((CONST_STRPTR)a[A_CMD]);
                        if (n > 0) {
                            buf[n] = 0;
                            if (sscanf(buf, "cancel %d", &cmdslot) == 1) cmd = ID_CANCEL;
                            else if (!strncmp(buf, "cancelsel", 9)) cmd = ID_CANCEL;
                            else if (!strncmp(buf, "drop", 4)) cmd = ID_DROP;
                            else if (!strncmp(buf, "quit", 4)) cmd = ID_QUIT;
                            else if (!strncmp(buf, "release", 7)) oca_front_release(f);
                        }
                    }
                }
                treq->tr_node.io_Command = TR_ADDREQUEST;
                treq->tr_time.tv_secs = 0;
                treq->tr_time.tv_micro = 100000;
                SendIO((struct IORequest *)treq);
                timer_pending = 1;
            }
        }
        while (oca_front_take(f, &e)) {         /* the bridge's events into the window */
            if (!app) continue;
            if (e.kind == OCA_EV_STATE) set(state, MUIA_Text_Contents, (IPTR)e.text);
            else if (e.kind == OCA_EV_CATALOG) { snprintf(line, sizeof line, "tools: %s", e.text); set(tools, MUIA_Text_Contents, (IPTR)line); }
            else if (e.kind == OCA_EV_REFUSED) {
                if (ncalls < CALLS) {
                    DoMethod(list, MUIM_List_InsertSingle, (IPTR)e.text, MUIV_List_Insert_Bottom);
                    slot_of[ncalls++] = -1;
                }
            } else if (e.kind == OCA_EV_END && e.slot >= 0 && e.slot < OCA_SLOTS && pos_of[e.slot] >= 0) {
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
        if (!oca_front_running(f)) running = 0;
        else if (cmd == ID_CANCEL) {            /* a running call: the selected one, or the slot named */
            if (cmdslot < 0 && app) {
                LONG act = (LONG)XGET(list, MUIA_List_Active);
                if (act >= 0 && act < ncalls) cmdslot = slot_of[act];
            }
            if (cmdslot < 0) for (i = 0; i < OCA_SLOTS; i++) if (pos_of[i] >= 0) cmdslot = i;
            if (cmdslot >= 0) oca_front_cancel(f, cmdslot);
        } else if (cmd == ID_DROP) oca_front_drop(f);
        else if (cmd == ID_QUIT && !quitting) {
            quitting = 1;
            if (app) set(state, MUIA_Text_Contents, (IPTR)"stopping");
            oca_front_quit(f);                  /* the bridge ends; oca_front_running then ends this loop */
        }
    }
    {
        const oca_bridge *b = oca_front_bridge(f);
        snprintf(line, sizeof line, "{\"ev\":\"ui\",\"ticks\":%lu,\"max_gap_ms\":%lu,\"final\":1,\"lost_events\":%d,\"calls\":%lu,\"answered\":%lu,"
                 "\"cancelled\":%lu,\"undeliverable\":%lu,\"busy\":%lu,\"connects\":%lu}",
                 (unsigned long)ticks, (unsigned long)maxgap, oca_front_lost(f), b->core.calls, b->core.answered, b->core.cancelled,
                 b->core.undeliverable, b->core.busy, b->connects);
        oca_front_log(f, line);
        /* a stop the bridge made by itself, which a retry cannot mend: an error for scripts (Ash, 410340a) */
        if (b->stop != OCA_STOP_NONE && !quitting) {
            rc = RETURN_ERROR;
            snprintf(line, sizeof line, "{\"ev\":\"exit\",\"stop\":%d,\"rc\":%d}", b->stop, rc);
            oca_front_log(f, line);
        }
    }
out:
    oca_front_stop(f);                          /* quits and waits if still running */
    if (timer_pending) {
        if (!CheckIO((struct IORequest *)treq)) AbortIO((struct IORequest *)treq);
        WaitIO((struct IORequest *)treq);
    }
    if (timer_open) CloseDevice((struct IORequest *)treq);
    if (treq) DeleteIORequest((struct IORequest *)treq);
    if (tport) DeleteMsgPort(tport);
    if (app) MUI_DisposeObject(app);
    if (MUIMasterBase) CloseLibrary(MUIMasterBase);
    if (McpLibBase) CloseLibrary(McpLibBase);
    free(native_ca);
    { volatile char *p = pw; size_t k; for (k = 0; k < sizeof pw; k++) p[k] = 0; }
    { volatile char *p = ntoken; size_t k; for (k = 0; k < sizeof ntoken; k++) p[k] = 0; }
    FreeArgs(rd);
    return rc;
}
