/* A provider that does not know what hosts it: the same source is linked into a program
 * with other providers (C), into a program of its own (A), or loaded (D, with -DMODULE).
 * It talks to its endpoint through mod_api only. Bench only, no interface proposal. */
#ifndef PROV_H
#define PROV_H
#include "../../aros/modapi.h"
#include "../../../src/core/mcp_json.h"
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#ifdef MODULE
#define __NOLIBBASE__
static struct ExecBase *SysBase;
static struct DosLibrary *DOSBase;
#endif
#include <proto/exec.h>
#include <proto/dos.h>

#define NCALLS 3
static const mod_api *api;
static mcp_session *session;
static uint64_t gen;
static struct Task *volatile task;
static volatile ULONG mask;
static volatile int stopping, finished, counts[3];

static void run(void);

/* Forbid: the task may only be signalled while it exists. */
static void wake(void *v) { (void)v; Forbid(); if (task) Signal(task, mask); Permit(); }
static void stop(void) { stopping = 1; wake(0); }
static int ended(void) { int f; Forbid(); f = finished; Permit(); return f; }
static int start(mcp_session *s, uint64_t g)
{
    struct TagItem t[] = { { NP_Entry, (IPTR)run }, { NP_Name, (IPTR)"mcp provider" }, { NP_StackSize, 24576 }, { TAG_DONE, 0 } };
    session = s;
    gen = g;
    stopping = finished = 0;
    counts[0] = counts[1] = counts[2] = 0;
    if (CreateNewProc(t)) return 1;
    finished = 1;
    return 0;
}
static size_t length(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

static void answer(mcp_pcall *c, uint64_t serial, mcp_writer *w, int err)
{
    if (w->err) {                   /* said, and not left empty */
        static const char full[] = "{\"error\":\"the answer does not fit\"}";
        size_t i;
        for (i = 0; i < sizeof full - 1; i++) c->buf[i] = full[i];
        w->len = sizeof full - 1;
        err = 1;
    }
    if (!api->answer(c, serial, w->len, err)) counts[1]++;
}
static void say(mcp_pcall *c, uint64_t serial, const char *key, const char *text, int err)
{
    mcp_writer w;
    mcp_w_init(&w, c->buf, c->cap);
    mcp_w_obj(&w);
    mcp_w_key(&w, key);
    mcp_w_latin1(&w, text, length(text));
    mcp_w_obj_end(&w);
    answer(c, serial, &w, err);
}
static int64_t __attribute__((unused)) number(mcp_pcall *c, const char *key, int64_t dflt)
{
    mcp_node nodes[16];
    mcp_doc d;
    int v;
    if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0 && (v = mcp_json_get(&d, 0, key)) >= 0) mcp_json_int(&d, v, &dflt);
    return dflt;
}
static void begin(BYTE sig) { mask = 1UL << sig; Forbid(); task = FindTask(0); Permit(); }
/* Forbid until the process is gone: then nobody is in this code. */
static void end(BYTE sig) { Forbid(); task = 0; FreeSignal(sig); finished = 1; }

#ifdef MODULE
/* The compiler may call these; nothing else is linked in. */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, __SIZE_TYPE__ n) { char *a = d; while (n--) *a++ = (char)c; return d; }
int memcmp(const void *x, const void *y, __SIZE_TYPE__ n) { const unsigned char *a = x, *b = y; for (; n--; a++, b++) if (*a != *b) return *a - *b; return 0; }
__SIZE_TYPE__ strlen(const char *s) { return length(s); }
#define PROVIDER(name, tools, n) \
    static const mod_info info = { tools, n, start, wake, stop, ended, counts }; \
    const mod_info *name(const mod_api *a); \
    __attribute__((section(".aros.startup"))) const mod_info *name(const mod_api *a) { api = a; SysBase = a->sysbase; DOSBase = a->dosbase; return &info; }
#else
#define PROVIDER(name, tools, n) \
    static const mod_info info = { tools, n, start, wake, stop, ended, counts }; \
    const mod_info *name(const mod_api *a); \
    const mod_info *name(const mod_api *a) { api = a; return &info; }
#endif
#endif
