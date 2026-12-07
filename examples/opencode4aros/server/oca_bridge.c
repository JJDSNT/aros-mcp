/* oca_bridge - see oca_bridge.h. */
#include "oca_bridge.h"
#include <stdio.h>
#include <string.h>

#define LOCK(b) (b)->net.ops.lock((b)->net.ops.ctx)
#define UNLOCK(b) (b)->net.ops.unlock((b)->net.ops.ctx)
/* up and quit are read by other tasks before they may lock: atomic, release/acquire. */
#define QUIT(b) __atomic_load_n(&(b)->quit, __ATOMIC_ACQUIRE)
#define SET_QUIT(b) __atomic_store_n(&(b)->quit, 1, __ATOMIC_RELEASE)
#define UP(b) __atomic_load_n(&(b)->up, __ATOMIC_ACQUIRE)

static void note(oca_bridge *b, int kind, const char *text)
{
    oca_event e;
    memset(&e, 0, sizeof e);
    e.kind = kind;
    e.slot = -1;
    e.gen = b->core.gen;
    e.text = text;
    if (b->cfg.event) b->cfg.event(b->cfg.event_ctx, &e);
}

/* ---- workers ---- */

static void worker(void *arg, int i)
{
    oca_bridge *b = arg;
    oca_worker *w = &b->wk[i];
    const char *why = NULL;
    oca_caller *c = oca_caller_new(&b->cfg, i, &why);
    LOCK(b);
    w->caller = c;
    w->why = c ? NULL : why;                    /* kept: the catalog names it when no worker can call */
    w->dead = c == NULL;
    UNLOCK(b);
    b->net.ops.wake_owner(b->net.ops.ctx);
    for (;;) {
        const char *method, *tool, *args;
        plat_worker_wait(&b->net, i);
        LOCK(b);
        if (QUIT(b) && !w->has_job) { UNLOCK(b); break; }
        if (!w->has_job || w->running || w->done) { UNLOCK(b); continue; }
        w->running = 1;
        method = w->method; tool = w->tool; args = w->args;
        if (b->cfg.test_gate && !strcmp(method, "tools/call")) { UNLOCK(b); b->cfg.test_gate(b->cfg.event_ctx, OCA_GATE_HANDED, i); LOCK(b); }
        if (w->cancel || !c) {                  /* cancelled before it began: nothing is sent */
            w->res.outcome = c ? OCA_R_CANCELLED : OCA_R_NONET;
            w->res.kind = OCA_K_NONE;
            w->res.effect = OCA_F_NONE;
            w->res.len = 0;
        } else if (oca_caller_arm(c)) {
            w->res.outcome = OCA_R_NONET;
            w->res.kind = OCA_K_NONE;
            w->res.effect = OCA_F_NONE;
            w->res.len = 0;
        } else {
            w->armed = 1;
            UNLOCK(b);
            if (b->cfg.test_gate && !strcmp(method, "tools/call")) b->cfg.test_gate(b->cfg.event_ctx, OCA_GATE_ARMED, i);
            oca_caller_run(c, method, tool, args, w->answer, sizeof w->answer, &w->res);
            LOCK(b);
            w->armed = 0;
            oca_caller_disarm(c);
        }
        w->running = 0;
        w->has_job = 0;
        w->done = 1;
        UNLOCK(b);
        b->net.ops.wake_owner(b->net.ops.ctx);
    }
    if (c) oca_caller_free(c);
    (void)why;
}

/* Hands a job to worker i; under no lock. */
static void job(oca_bridge *b, int i, const char *method, const char *tool, const char *args)
{
    LOCK(b);
    b->wk[i].method = method;
    b->wk[i].tool = tool;
    b->wk[i].args = args;
    b->wk[i].cancel = 0;
    b->wk[i].done = 0;
    b->wk[i].has_job = 1;
    UNLOCK(b);
    b->net.ops.wake_workers(b->net.ops.ctx);
}

/* ---- the core's operations, in the net task ---- */

static int op_send(void *ctx, const char *text, size_t n)
{
    oca_bridge *b = ctx;
    return oca_link_send(&b->link, text, n);
}

static int op_submit(void *ctx, int slot)
{
    oca_bridge *b = ctx;
    oca_slot *s = &b->core.slot[slot];
    int busy;
    LOCK(b);
    busy = b->wk[slot].dead || !b->wk[slot].caller || b->wk[slot].has_job || b->wk[slot].done;
    UNLOCK(b);
    if (busy) return -1;
    job(b, slot, "tools/call", s->tool, s->args);
    return 0;
}

static void op_cancel(void *ctx, int slot)
{
    oca_bridge *b = ctx;
    oca_worker *w = &b->wk[slot];
    char text[64];
    int armed, running;
    LOCK(b);
    w->cancel = 1;
    armed = w->armed;
    running = w->running;
    if (armed) oca_caller_cancel(w->caller);
    UNLOCK(b);
    snprintf(text, sizeof text, "cancel slot %d: %s", slot, armed ? "armed" : running ? "taken, not armed" : "not taken");
    note(b, OCA_EV_NOTE, text);
}

static void op_event(void *ctx, const oca_event *e)
{
    oca_bridge *b = ctx;
    if (b->cfg.event) b->cfg.event(b->cfg.event_ctx, e);
}

static uint32_t op_ms(void *ctx) { return plat_ms(&((oca_bridge *)ctx)->net); }

/* Completions and commands; in the net task, between waits. */
static void service(oca_bridge *b)
{
    int i, drop;
    int cancels[OCA_SLOTS];
    for (i = 0; i < OCA_SLOTS; i++) {
        oca_worker *w = &b->wk[i];
        oca_result r;
        LOCK(b);
        if (!w->done || b->core.slot[i].state != OCA_RUNNING) { UNLOCK(b); continue; }   /* the catalog's is its own */
        r = w->res;
        UNLOCK(b);
        oca_done(&b->core, i, r.outcome, r.kind, r.effect, w->answer, r.len);   /* read before the worker is reused */
        LOCK(b);
        w->done = 0;
        UNLOCK(b);
    }
    LOCK(b);
    drop = b->drop;
    b->drop = 0;
    for (i = 0; i < OCA_SLOTS; i++) { cancels[i] = b->cancel_req[i]; b->cancel_req[i] = 0; }
    UNLOCK(b);
    for (i = 0; i < OCA_SLOTS; i++)
        if (cancels[i] && oca_cancel_local(&b->core, i)) note(b, OCA_EV_NOTE, "cancelled on AROS by the user");
    if (drop && b->link.ws) {
        note(b, OCA_EV_NOTE, "connection dropped on request");
        b->dropped = 1;                         /* the connection loop ends it */
    }
}

/* Serves completions and commands, then sleeps until a wake or ms; 1 when told to quit. For
 * callers that look again at what changed after each wake. */
static int wait_once(oca_bridge *b, long ms)
{
    fd_set r, w;
    service(b);
    if (QUIT(b)) return 1;
    FD_ZERO(&r); FD_ZERO(&w);
    if (plat_select(&b->net, 0, &r, &w, ms) & PLAT_BREAK) return 1;
    service(b);
    return QUIT(b) ? 1 : 0;
}

/* The whole of ms (a backoff), serving what wakes it meanwhile; 1 when told to quit. */
static int idle(oca_bridge *b, long ms)
{
    uint32_t end = plat_ms(&b->net) + (uint32_t)ms;
    int32_t left;
    while ((left = (int32_t)(end - plat_ms(&b->net))) > 0)
        if (wait_once(b, left)) return 1;
    return QUIT(b) ? 1 : 0;
}

/* The catalog for the next connection, through a free worker. 0 kept some tools; -1 try again
 * later; -2 the native endpoint refused the token; -3 no worker can make a native call (the
 * configuration: a token the library refuses, no TLS library...); -4 the native certificate failed
 * verification. -2 to -4 are not retried: a retry cannot mend them. */
static int catalog(oca_bridge *b)
{
    int i = -1, k;
    uint32_t end = plat_ms(&b->net) + (uint32_t)b->cfg.call_timeout_ms + 5000;
    while (i < 0) {
        int j, dead = 0;
        const char *why = NULL;
        LOCK(b);
        for (j = 0; j < OCA_SLOTS; j++) {
            if (b->wk[j].dead) { dead++; if (!why) why = b->wk[j].why; }
            if (!b->wk[j].dead && b->wk[j].caller && b->core.slot[j].state == OCA_FREE && !b->wk[j].has_job && !b->wk[j].done) { i = j; break; }
        }
        UNLOCK(b);
        if (i < 0 && dead == OCA_SLOTS) {      /* every worker failed to make its caller: the same cause for all */
            char t[300];
            snprintf(t, sizeof t, "no native call can be made: %s", why ? why : "the caller was refused");
            note(b, OCA_EV_NOTE, t);
            return -3;
        }
        if (i < 0 && wait_once(b, 1000)) return -1;    /* a completion frees a worker and wakes this */
        if ((int32_t)(end - plat_ms(&b->net)) <= 0) { note(b, OCA_EV_NOTE, "no free worker for the catalog"); return -1; }
    }
    job(b, i, "tools/list", NULL, NULL);
    for (;;) {
        oca_result r;
        LOCK(b);
        k = b->wk[i].done;
        if (k) r = b->wk[i].res;                /* the worker's until done: read only after it */
        UNLOCK(b);
        if (k) {
            LOCK(b);
            b->wk[i].done = 0;
            UNLOCK(b);
            if (r.outcome != OCA_R_OK || r.kind != OCA_K_RESULT) {
                char t[300];
                if (r.outcome == OCA_R_TLS)     /* the reason, and whether the certificate itself failed */
                    snprintf(t, sizeof t, "the native endpoint did not list its tools (tls: %s%s)", r.why ? r.why : "handshake failed",
                             r.tls_flags ? "; the certificate failed verification" : "");
                else
                    snprintf(t, sizeof t, "the native endpoint did not list its tools (%s)", oca_outcome_name(r.outcome));
                note(b, OCA_EV_NOTE, t);
                if (r.outcome == OCA_R_TLS && r.tls_flags) return -4;
                return r.outcome == OCA_R_AUTH ? -2 : -1;   /* ADR 015: its token refused: not retried */
            }
            k = oca_set_catalog(&b->core, b->wk[i].answer, r.len, b->cfg.tools);
            if (k <= 0) { note(b, OCA_EV_NOTE, k < 0 ? "the native tools/list was not a list" : "none of the selected tools is offered"); return -1; }
            return 0;
        }
        if (QUIT(b)) return -1;
        if ((int32_t)(end - plat_ms(&b->net)) <= 0) { note(b, OCA_EV_NOTE, "the catalog took too long"); return -1; }
        if (wait_once(b, (int32_t)(end - plat_ms(&b->net)))) return -1;   /* the worker's completion wakes it */
    }
}

static void wake(void *ctx)                     /* on oc_ws's task */
{
    oca_bridge *b = ctx;
    b->net.ops.wake_owner(b->net.ops.ctx);
}

/* Incoming messages up to the largest request the core takes, a few unread. */
#define LINK_MAX (OCA_ARGS_MAX + 8192)
#define LINK_QUEUE 8

int oca_bridge_run(oca_bridge *b, const oca_cfg *cfg)
{
    oca_ops ops = { op_send, op_submit, op_cancel, op_event, op_ms, NULL };
    long delay = 500;
    int i, k0;
    char t[300];
    b->cfg = *cfg;
    b->stop = OCA_STOP_NONE;
    if (!plat_init(&b->net)) return -1;
    ops.ctx = b;
    oca_init(&b->core, &ops, "aros-mcp-bridge", "0.1");
    if (!plat_workers_start(&b->net, OCA_SLOTS, 65536, worker, b)) {
        SET_QUIT(b);
        b->net.ops.wake_workers(b->net.ops.ctx);
        plat_workers_join(&b->net);
        plat_done(&b->net);
        return -1;
    }
    __atomic_store_n(&b->up, 1, __ATOMIC_RELEASE);  /* from here commands may lock */
    note(b, OCA_EV_STATE, "started");
    while (!QUIT(b)) {
        if (cfg->max_connects && b->connects >= (unsigned long)cfg->max_connects) break;
        note(b, OCA_EV_STATE, "listing the native tools");
        if ((k0 = catalog(b)) != 0) {
            if (QUIT(b)) break;
            if (k0 == -2) { b->stop = OCA_STOP_NATIVE_AUTH; note(b, OCA_EV_STATE, "stopped: the native endpoint refused its token (HTTP 401); not retried"); break; }
            if (k0 == -3) { b->stop = OCA_STOP_NATIVE_CALLER; note(b, OCA_EV_STATE, "stopped: no native call can be made (see the note); not retried"); break; }
            if (k0 == -4) {
                b->stop = OCA_STOP_NATIVE_CERT;
                note(b, OCA_EV_STATE, "stopped: the native endpoint's certificate failed verification (check NATIVECA and NATIVENAME); not retried");
                break;
            }
            snprintf(t, sizeof t, "retrying in %ld ms", delay);
            note(b, OCA_EV_STATE, t);
            if (idle(b, delay)) break;
            delay = delay * 2 > 10000 ? 10000 : delay * 2;
            continue;
        }
        note(b, OCA_EV_STATE, "connecting");
        b->connects++;
        b->dropped = 0;
        if (oca_link_open(&b->link, cfg->engine, cfg->name, cfg->dir, cfg->password, cfg->engine_ca, LINK_MAX, LINK_QUEUE, wake, b)) {
            snprintf(t, sizeof t, "not attached: %s", b->link.why);
            b->stop = OCA_STOP_ENGINE_LINK;
            note(b, OCA_EV_STATE, t);
            break;
        }
        for (;;) {                              /* one connection: woken by the link, workers, commands */
            fd_set r, w;
            const char *m;
            size_t n;
            int k;
            service(b);
            if (QUIT(b) || b->dropped) break;
            while ((k = oca_link_next(&b->link, &m, &n)) == 1) {
                if (!b->core.open) { oca_opened(&b->core); note(b, OCA_EV_STATE, "connected"); }
                oca_message(&b->core, m, n);
            }
            if (k == 0 && b->link.open && !b->core.open) { oca_opened(&b->core); note(b, OCA_EV_STATE, "connected"); }
            if (k < 0) break;
            if (b->core.initialized) delay = 500;
            FD_ZERO(&r); FD_ZERO(&w);
            if (plat_select(&b->net, 0, &r, &w, -1) & PLAT_BREAK) break;
        }
        if (b->core.open) {
            oca_closed(&b->core);               /* running calls: cancelled, answers dropped */
            snprintf(t, sizeof t, "disconnected: %s", b->link.ws && !b->dropped && !QUIT(b) && b->link.why[0] ? b->link.why : "closed here");
        } else if (b->link.status == 401) {        /* ADR 015: credentials refused; a retry cannot help */
            oca_link_close(&b->link);
            b->stop = OCA_STOP_ENGINE_AUTH;
            note(b, OCA_EV_STATE, "not attached: HTTP 401, the engine refused the credentials (pair again, or check the password); not retried");
            break;
        } else if (b->link.status)
            snprintf(t, sizeof t, "not attached: HTTP %ld; retrying in %ld ms", b->link.status, delay);
        else
            snprintf(t, sizeof t, "not attached: %s; retrying in %ld ms", b->link.why[0] ? b->link.why : "closed here", delay);
        oca_link_close(&b->link);               /* joins oc_ws's task; nothing of it is left */
        note(b, OCA_EV_STATE, t);
        if (QUIT(b)) break;
        if (b->core.gen && strncmp(t, "not attached", 12)) {
            snprintf(t, sizeof t, "reconnecting in %ld ms", delay);
            note(b, OCA_EV_STATE, t);
        }
        if (idle(b, delay)) break;
        delay = delay * 2 > 10000 ? 10000 : delay * 2;
    }
    /* Quit: cancel what runs, let the runs end (each bounded), record them, then join. */
    note(b, OCA_EV_STATE, "stopping");
    if (b->core.open) oca_closed(&b->core);
    oca_link_close(&b->link);
    for (i = 0; i < OCA_SLOTS; i++) if (b->core.slot[i].state == OCA_RUNNING) oca_cancel_local(&b->core, i);
    for (;;) {
        int busy = 0;
        service(b);
        LOCK(b);
        for (i = 0; i < OCA_SLOTS; i++) busy |= b->core.slot[i].state == OCA_RUNNING || b->wk[i].has_job;
        UNLOCK(b);
        if (!busy) break;
        {                                       /* each completion wakes this; runs are bounded */
            fd_set r, w;
            FD_ZERO(&r); FD_ZERO(&w);
            plat_select(&b->net, 0, &r, &w, 1000);
        }
    }
    LOCK(b);                                    /* a command after this does not touch the plat */
    SET_QUIT(b);
    __atomic_store_n(&b->up, 0, __ATOMIC_RELEASE);
    UNLOCK(b);
    b->net.ops.wake_workers(b->net.ops.ctx);
    plat_workers_join(&b->net);
    note(b, OCA_EV_STATE, "stopped");
    plat_done(&b->net);
    return 0;
}

/* Commands: the flag and the wake under the lock, and only while up, so a command never writes to a
 * plat that is not, or no longer, initialized. */
int oca_bridge_cancel(oca_bridge *b, int slot)
{
    int ok;
    if (slot < 0 || slot >= OCA_SLOTS || !UP(b)) return 0;
    LOCK(b);
    if ((ok = UP(b)) != 0) {
        b->cancel_req[slot] = 1;
        b->net.ops.wake_owner(b->net.ops.ctx);
    }
    UNLOCK(b);
    return ok;
}

int oca_bridge_drop(oca_bridge *b)
{
    int ok;
    if (!UP(b)) return 0;
    LOCK(b);
    if ((ok = UP(b)) != 0) {
        b->drop = 1;
        b->net.ops.wake_owner(b->net.ops.ctx);
    }
    UNLOCK(b);
    return ok;
}

int oca_bridge_quit(oca_bridge *b)
{
    int ok;
    SET_QUIT(b);                                /* seen at the next check even before it is up */
    if (!UP(b)) return 0;
    LOCK(b);
    if ((ok = UP(b)) != 0) plat_stop(&b->net);
    UNLOCK(b);
    return ok;
}
