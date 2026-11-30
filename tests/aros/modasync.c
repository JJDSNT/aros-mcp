/* A provider module with a process of its own. No startup code, no linked library. */
#include "modapi.h"
#include <exec/tasks.h>
#include <dos/dostags.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/dos.h>

const mod_info *mod_entry(const mod_api *a);
struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
static const mod_api *api;
static mcp_node sn[3][16];
static mcp_tool tools[3] = {
    { "m_now", 0, "Answers at once", "{\"type\":\"object\"}", sn[0], 16, 1, 1, 0, 0, { 0, 0, 0 } },
    { "m_slow", 0, "Answers in a second", "{\"type\":\"object\"}", sn[1], 16, 1, 1, 0, 0, { 0, 0, 0 } },
    { "m_hold", 0, "Answers when the module stops", "{\"type\":\"object\"}", sn[2], 16, 1, 1, 0, 0, { 0, 0, 0 } },
};
static mcp_session *session;
static uint64_t gen;
static struct Task *volatile task;
static volatile ULONG mask, stopping, finished;

/* The compiler may call these; nothing is linked in. */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, __SIZE_TYPE__ n) { char *a = d; while (n--) *a++ = (char)c; return d; }

static void put(char *b, const char *t) { while (*t) *b++ = *t++; }

static void run(void)
{
    mcp_pcall *c, *held[4] = { 0, 0, 0, 0 };
    uint64_t serial, hserial[4];
    BYTE sig = AllocSignal(-1);
    int i;
    mask = 1UL << sig;
    Forbid();
    task = FindTask(0);
    Permit();
    while (!stopping) {
        while ((c = api->take(session, gen)) != 0) {
            char k = c->tool->name[2];
            serial = c->serial;
            if (k == 'h') { for (i = 0; i < 4 && held[i]; i++) ; if (i < 4) { held[i] = c; hserial[i] = serial; continue; } }
            if (k == 's') Delay(50);
            put(c->buf, k == 'n' ? "\"now\"" : "\"slow\"");
            api->answer(c, serial, k == 'n' ? 5 : 6, 0);
        }
        if (!stopping) Wait(mask);
    }
    for (i = 0; i < 4; i++) if (held[i]) { put(held[i]->buf, "module stopping"); api->answer(held[i], hserial[i], 15, 1); }
    while (!api->close(session, gen)) Delay(1);
    Forbid();                       /* until the process is gone: then nobody is in this code */
    task = 0;
    FreeSignal(sig);
    finished = 1;
}

static int start(mcp_session *s, uint64_t g)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)run }, { NP_Name, (IPTR)"mcp module" }, { NP_StackSize, 8192 }, { TAG_DONE, 0 } };
    session = s;
    gen = g;
    stopping = finished = 0;
    return CreateNewProc(t) != 0;
}
static void wake(void *v) { (void)v; Forbid(); if (task) Signal(task, mask); Permit(); }
static void stop(void) { stopping = 1; wake(0); }
static int ended(void) { int f; Forbid(); f = (int)finished; Permit(); return f; }
static const mod_info info = { tools, 3, start, wake, stop, ended, 0 };

__attribute__((section(".aros.startup"))) const mod_info *mod_entry(const mod_api *a)
{
    api = a;
    SysBase = a->sysbase;
    DOSBase = a->dosbase;
    return &info;
}
