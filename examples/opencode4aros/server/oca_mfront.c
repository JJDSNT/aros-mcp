/* oca_mfront - see oca_mfront.h. */
#include "oca_mfront.h"
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#define RING 64

struct oca_mfront {
    oca_multi m;                    /* first: the bridge's own memory, fixed */
    oca_multi_cfg cfg;
    char engine[200], dir[400], password[OCA_PAIR_TOKEN_MAX], engine_ca[256];
    struct SignalSemaphore sem;     /* the ring and the log */
    oca_mfront_ev ring[RING];
    int head, tail, lost;
    struct Task *ui;
    BYTE sig, done_sig;
    BPTR log;
    struct Task *net;
    volatile int done;
};

static void logline(oca_mfront *f, const char *s)
{
    if (f->log) { Write(f->log, (APTR)s, (LONG)strlen(s)); Write(f->log, (APTR)"\n", 1); }
}

static const char *kind_name(int k)
{
    static const char *const n[] = { "state", "catalog", "call", "end", "note", "refused" };
    return k == OCA_MEV_ATT ? "att" : k == OCA_MEV_SERVER ? "server" : k == OCA_MEV_REMOVED ? "removed"
           : k >= 0 && k <= OCA_EV_REFUSED ? n[k] : "?";
}

/* In the net task: format, log, queue, signal. */
static void event(void *ctx, const oca_mevent *me)
{
    oca_mfront *f = ctx;
    oca_mfront_ev v;
    char line[320];
    const oca_event *e = &me->e;
    memset(&v, 0, sizeof v);
    v.kind = e->kind;
    v.index = me->index;
    v.state = me->state;
    v.slot = e->slot;
    v.outcome = e->outcome;
    v.effect = e->effect;
    v.delivered = e->delivered;
    snprintf(v.att, sizeof v.att, "%s", me->att ? me->att : "");
    if (e->kind == OCA_EV_END)
        snprintf(v.text, sizeof v.text, "%s: %s (%s)", e->tool ? e->tool : "", oca_outcome_name(e->outcome),
                 e->effect == OCA_F_NONE ? "effect none" : e->effect == OCA_F_UNKNOWN ? "effect unknown" : "done");
    else if (e->kind == OCA_EV_CALL)
        snprintf(v.text, sizeof v.text, "call %s", e->tool ? e->tool : "");
    else
        snprintf(v.text, sizeof v.text, "%s", e->text ? e->text : "");
    snprintf(line, sizeof line, "%s %s %s", kind_name(e->kind), v.att, v.text);
    ObtainSemaphore(&f->sem);
    logline(f, line);
    if ((f->head + 1) % RING == f->tail) f->lost++;
    else {
        f->ring[f->head] = v;
        f->head = (f->head + 1) % RING;
    }
    ReleaseSemaphore(&f->sem);
    Signal(f->ui, 1UL << f->sig);
}

/* The bridge's process. It ends under Forbid() so its code stays until it is gone. */
static void net_entry(void)
{
    oca_mfront *f = FindTask(NULL)->tc_UserData;
    if (oca_multi_run(&f->m, &f->cfg)) {
        ObtainSemaphore(&f->sem);
        logline(f, "the multi bridge did not start");
        ReleaseSemaphore(&f->sem);
    }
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

oca_mfront *oca_mfront_start(const oca_multi_cfg *cfg, const char *log, const char **why)
{
    oca_mfront *f = AllocVec(sizeof *f, MEMF_ANY | MEMF_CLEAR);
    if (!f) { *why = "no memory"; return NULL; }
    f->sig = f->done_sig = -1;
    f->cfg = *cfg;
    f->cfg.engine = copy(f->engine, sizeof f->engine, cfg->engine);
    f->cfg.dir = copy(f->dir, sizeof f->dir, cfg->dir);
    f->cfg.password = copy(f->password, sizeof f->password, cfg->password);
    f->cfg.engine_ca = copy(f->engine_ca, sizeof f->engine_ca, cfg->engine_ca);
    f->cfg.event = event;
    f->cfg.event_ctx = f;
    InitSemaphore(&f->sem);
    f->ui = FindTask(NULL);
    f->sig = AllocSignal(-1);
    f->done_sig = AllocSignal(-1);
    if (f->sig < 0 || f->done_sig < 0) { *why = "no signals"; oca_mfront_stop(f); return NULL; }
    if (log && !(f->log = Open((CONST_STRPTR)log, MODE_NEWFILE))) { *why = "cannot open the log"; oca_mfront_stop(f); return NULL; }
    {
        struct TagItem t[] = { { NP_Entry, (IPTR)net_entry }, { NP_Name, (IPTR)"OpenCode remote bridge" }, { NP_StackSize, 65536 },
                               { NP_UserData, (IPTR)f }, { TAG_DONE, 0 } };
        if (!(f->net = (struct Task *)CreateNewProc(t))) { *why = "no process for the bridge"; oca_mfront_stop(f); return NULL; }
    }
    return f;
}

ULONG oca_mfront_mask(oca_mfront *f) { return 1UL << f->sig | 1UL << f->done_sig; }
int oca_mfront_running(oca_mfront *f) { return f->net && !f->done; }
int oca_mfront_up(oca_mfront *f) { return oca_multi_up(&f->m); }
int oca_mfront_lost(oca_mfront *f) { return f->lost; }
int oca_mfront_add(oca_mfront *f, const oca_att_cfg *a) { return oca_multi_add(&f->m, a); }
int oca_mfront_remove(oca_mfront *f, const char *name) { return oca_multi_remove(&f->m, name); }

int oca_mfront_take(oca_mfront *f, oca_mfront_ev *e)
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

void oca_mfront_log(oca_mfront *f, const char *line)
{
    ObtainSemaphore(&f->sem);
    logline(f, line);
    ReleaseSemaphore(&f->sem);
}

void oca_mfront_stop(oca_mfront *f)
{
    if (!f) return;
    if (f->net) {
        oca_multi_quit(&f->m);              /* links closed, the hub stopped, its workers joined */
        while (!f->done) Wait(1UL << f->done_sig);
    }
    if (f->log) Close(f->log);
    if (f->sig >= 0) FreeSignal(f->sig);
    if (f->done_sig >= 0) FreeSignal(f->done_sig);
    { volatile char *p = f->password; size_t i; for (i = 0; i < sizeof f->password; i++) p[i] = 0; }
    FreeVec(f);
}
