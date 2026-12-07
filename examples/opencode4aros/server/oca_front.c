/* oca_front - see oca_front.h. */
#include "oca_front.h"
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#define RING 64

struct oca_front {
    oca_bridge b;                   /* first: the bridge's own memory, fixed */
    oca_cfg cfg;
    char engine[200], name[64], dir[400], password[OCA_PAIR_TOKEN_MAX], tools[400], path[64], engine_ca[256], native_name[256];
    char native_token[260];         /* ADR 015: copies, wiped at stop */
    char *native_ca;                /* AllocVec'd copy, or NULL */
    int released;                   /* atomic: oca_front_release() for a held worker */
    struct SignalSemaphore sem;     /* the ring and the log */
    oca_front_ev ring[RING];
    int head, tail, lost;
    struct Task *ui;
    BYTE sig, done_sig;
    BPTR log;
    struct Task *net;
    volatile int done;
};

static void logline(oca_front *f, const char *s)
{
    if (f->log) { Write(f->log, (APTR)s, (LONG)strlen(s)); Write(f->log, (APTR)"\n", 1); }
}

static const char *eff(int e) { return e == OCA_F_NONE ? "none" : e == OCA_F_UNKNOWN ? "unknown" : "done"; }

/* In the bridge's tasks (the net task): format, log, queue, signal. */
static void event(void *ctx, const oca_event *e)
{
    static const char *const kinds[] = { "state", "catalog", "call", "end", "note", "refused" };
    oca_front *f = ctx;
    char line[OCA_FRONT_LINE + 160];
    oca_front_ev *q;
    if (e->kind == OCA_EV_REFUSED)
        snprintf(line, sizeof line, "{\"ev\":\"refused\",\"gen\":%u,\"id\":\"%s\",\"tool\":\"%s\",\"reason\":\"%s\",\"effect\":\"%s\",\"occupied\":%d}",
                 e->gen, e->id ? e->id : "", e->tool ? e->tool : "", e->reason ? e->reason : "", eff(e->effect), e->occupied);
    else if (e->kind == OCA_EV_END)
        snprintf(line, sizeof line, "{\"ev\":\"end\",\"gen\":%u,\"slot\":%d,\"outcome\":\"%s\",\"effect\":\"%s\",\"delivered\":%d,\"ms\":%lu,"
                 "\"tool\":\"%s\",\"id\":\"%s\"%s%s%s}", e->gen, e->slot, oca_outcome_name(e->outcome), eff(e->effect), e->delivered,
                 (unsigned long)e->ms, e->tool ? e->tool : "", e->id ? e->id : "", e->text ? ",\"text\":\"" : "", e->text ? e->text : "",
                 e->text ? "\"" : "");
    else if (e->kind == OCA_EV_CATALOG)
        snprintf(line, sizeof line, "{\"ev\":\"catalog\",\"gen\":%u,\"bytes\":%lu}", e->gen, (unsigned long)strlen(e->text ? e->text : ""));
    else
        snprintf(line, sizeof line, "{\"ev\":\"%s\",\"gen\":%u,\"slot\":%d%s%s%s%s%s%s}", kinds[e->kind], e->gen, e->slot,
                 e->tool ? ",\"tool\":\"" : "", e->tool ? e->tool : "", e->tool ? "\"" : "",
                 e->text ? ",\"text\":\"" : "", e->text ? e->text : "", e->text ? "\"" : "");
    ObtainSemaphore(&f->sem);
    logline(f, line);
    if ((f->head + 1) % RING == f->tail) f->lost++;
    else {
        q = &f->ring[f->head];
        memset(q, 0, sizeof *q);
        q->kind = e->kind; q->slot = e->slot; q->gen = e->gen;
        q->outcome = e->outcome; q->effect = e->effect; q->delivered = e->delivered; q->occupied = e->occupied;
        if (e->kind == OCA_EV_CALL)
            snprintf(q->text, sizeof q->text, "#%s %s (slot %d)%s%s", e->id ? e->id : "?", e->tool ? e->tool : "?", e->slot,
                     e->session && *e->session ? " session " : "", e->session && *e->session ? e->session : "");
        else if (e->kind == OCA_EV_END)
            snprintf(q->text, sizeof q->text, "#%s %s: %s, effect %s, %s, %lu ms", e->id ? e->id : "?", e->tool ? e->tool : "?",
                     oca_outcome_name(e->outcome), e->effect == OCA_F_UNKNOWN ? "UNKNOWN" : eff(e->effect),
                     e->delivered ? "answered" : e->text ? e->text : "not answered", (unsigned long)e->ms);
        else if (e->kind == OCA_EV_REFUSED)
            snprintf(q->text, sizeof q->text, "#%s %s: refused, %s (%d running), nothing sent", e->id ? e->id : "?",
                     e->tool ? e->tool : "?", e->reason ? e->reason : "?", e->occupied);
        else if (e->kind == OCA_EV_CATALOG) {
            int i;
            size_t n = 0;
            for (i = 0; i < f->b.core.ntools && n < sizeof q->text; i++) {
                int k = snprintf(q->text + n, sizeof q->text - n, "%s%s", i ? ", " : "", f->b.core.names[i]);
                if (k < 0) break;
                n += (size_t)k;
            }
        } else snprintf(q->text, sizeof q->text, "%s", e->text ? e->text : "");
        f->head = (f->head + 1) % RING;
    }
    ReleaseSemaphore(&f->sem);
    Signal(f->ui, 1UL << f->sig);
}

/* Benches only (cfg.test_gate given): a worker is held at each gate until oca_front_release(), at
 * most 60 s, and says so in the log and the ring first. */
static void gate(void *ctx, int where, int slot)
{
    oca_front *f = ctx;
    oca_event e;
    char text[48];
    int i;
    snprintf(text, sizeof text, "gate %s slot %d", where == OCA_GATE_HANDED ? "handed" : "armed", slot);
    memset(&e, 0, sizeof e);
    e.kind = OCA_EV_NOTE;
    e.slot = slot;
    e.gen = f->b.core.gen;
    e.text = text;
    event(f, &e);
    for (i = 0; i < 3000 && !__atomic_exchange_n(&f->released, 0, __ATOMIC_ACQ_REL); i++) Delay(1);
}

/* The bridge's process. It ends under Forbid() so its code stays until it is gone. */
static void net_entry(void)
{
    oca_front *f = FindTask(NULL)->tc_UserData;
    oca_bridge_run(&f->b, &f->cfg);
    Forbid();
    f->done = 1;
    Signal(f->ui, 1UL << f->done_sig);
}

static const char *copy(char *dst, size_t cap, const char *s)
{
    if (!s) return NULL;
    snprintf(dst, cap, "%s", s);
    return dst;
}

oca_front *oca_front_start(const oca_cfg *cfg, const char *log, const char **why)
{
    oca_front *f = AllocVec(sizeof *f, MEMF_ANY | MEMF_CLEAR);
    if (!f) { *why = "no memory"; return NULL; }
    f->cfg = *cfg;
    f->cfg.engine = copy(f->engine, sizeof f->engine, cfg->engine);
    f->cfg.name = copy(f->name, sizeof f->name, cfg->name);
    f->cfg.dir = copy(f->dir, sizeof f->dir, cfg->dir);
    f->cfg.password = copy(f->password, sizeof f->password, cfg->password);
    f->cfg.native_token = copy(f->native_token, sizeof f->native_token, cfg->native_token);
    f->cfg.tools = copy(f->tools, sizeof f->tools, cfg->tools);
    f->cfg.native_path = copy(f->path, sizeof f->path, cfg->native_path ? cfg->native_path : "/mcp");
    f->cfg.engine_ca = copy(f->engine_ca, sizeof f->engine_ca, cfg->engine_ca);
    f->cfg.native_name = copy(f->native_name, sizeof f->native_name, cfg->native_name);
    if (cfg->native_ca) {
        if (!(f->native_ca = AllocVec(strlen(cfg->native_ca) + 1, MEMF_ANY))) { *why = "no memory"; FreeVec(f); return NULL; }
        strcpy(f->native_ca, cfg->native_ca);
    }
    f->cfg.native_ca = f->native_ca;
    f->cfg.test_gate = cfg->test_gate ? gate : NULL;
    f->cfg.event = event;
    f->cfg.event_ctx = f;
    InitSemaphore(&f->sem);
    f->ui = FindTask(NULL);
    f->sig = AllocSignal(-1);
    f->done_sig = AllocSignal(-1);
    if (f->sig < 0 || f->done_sig < 0) { *why = "no signals"; oca_front_stop(f); return NULL; }
    if (log && !(f->log = Open((CONST_STRPTR)log, MODE_NEWFILE))) { *why = "cannot open the log"; oca_front_stop(f); return NULL; }
    {
        struct TagItem t[] = { { NP_Entry, (IPTR)net_entry }, { NP_Name, (IPTR)"OpenCode bridge" }, { NP_StackSize, 65536 },
                               { NP_UserData, (IPTR)f }, { TAG_DONE, 0 } };
        if (!(f->net = (struct Task *)CreateNewProc(t))) { *why = "no process for the bridge"; oca_front_stop(f); return NULL; }
    }
    return f;
}

ULONG oca_front_mask(oca_front *f) { return 1UL << f->sig | 1UL << f->done_sig; }
int oca_front_running(oca_front *f) { return f->net && !f->done; }
int oca_front_lost(oca_front *f) { return f->lost; }
const oca_bridge *oca_front_bridge(oca_front *f) { return &f->b; }
int oca_front_cancel(oca_front *f, int slot) { return oca_bridge_cancel(&f->b, slot); }
int oca_front_drop(oca_front *f) { return oca_bridge_drop(&f->b); }
void oca_front_quit(oca_front *f) { oca_bridge_quit(&f->b); }
void oca_front_release(oca_front *f) { __atomic_store_n(&f->released, 1, __ATOMIC_RELEASE); }

int oca_front_take(oca_front *f, oca_front_ev *e)
{
    int got = 0;
    ObtainSemaphore(&f->sem);
    if (f->tail != f->head) {
        *e = f->ring[f->tail];
        f->tail = (f->tail + 1) % RING;
        got = 1;
    }
    ReleaseSemaphore(&f->sem);
    return got;
}

void oca_front_log(oca_front *f, const char *line)
{
    ObtainSemaphore(&f->sem);
    logline(f, line);
    ReleaseSemaphore(&f->sem);
}

void oca_front_stop(oca_front *f)
{
    if (!f) return;
    if (f->net) {
        oca_bridge_quit(&f->b);             /* the net task cancels what runs, joins its workers, ends */
        while (!f->done) Wait(1UL << f->done_sig);
    }
    if (f->log) Close(f->log);
    if (f->sig >= 0) FreeSignal(f->sig);
    if (f->done_sig >= 0) FreeSignal(f->done_sig);
    if (f->native_ca) FreeVec(f->native_ca);
    { volatile char *p = f->password; size_t i; for (i = 0; i < sizeof f->password; i++) p[i] = 0; }
    { volatile char *p = f->native_token; size_t i; for (i = 0; i < sizeof f->native_token; i++) p[i] = 0; }
    FreeVec(f);
}
