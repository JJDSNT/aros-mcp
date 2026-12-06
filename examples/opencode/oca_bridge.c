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
    return oca_ws_send_text(&b->ws, text, n, 10000);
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
    LOCK(b);
    w->cancel = 1;
    if (w->armed) oca_caller_cancel(w->caller);
    UNLOCK(b);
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
    if (drop && b->ws.state == OCA_WS_OPEN) {
        note(b, OCA_EV_NOTE, "connection dropped on request");
        oca_ws_close(&b->ws, 1001);
    }
}

/* Waits ms while serving completions and commands; 1 when told to quit. */
static int idle(oca_bridge *b, long ms)
{
    uint32_t end = plat_ms(&b->net) + (uint32_t)ms;
    for (;;) {
        fd_set r, w;
        int32_t left;
        service(b);
        if (QUIT(b)) return 1;
        left = (int32_t)(end - plat_ms(&b->net));
        if (left <= 0) return 0;
        FD_ZERO(&r); FD_ZERO(&w);
        if (plat_select(&b->net, 0, &r, &w, left > 250 ? 250 : left) & PLAT_BREAK) return 1;
    }
}

/* The catalog for the next connection, through a free worker. 0 kept some tools. */
static int catalog(oca_bridge *b)
{
    int i = -1, k;
    uint32_t end = plat_ms(&b->net) + (uint32_t)b->cfg.call_timeout_ms + 5000;
    while (i < 0) {
        int j;
        LOCK(b);
        for (j = 0; j < OCA_SLOTS; j++)
            if (!b->wk[j].dead && b->wk[j].caller && b->core.slot[j].state == OCA_FREE && !b->wk[j].has_job && !b->wk[j].done) { i = j; break; }
        UNLOCK(b);
        if (i < 0 && idle(b, 100)) return -1;
        if ((int32_t)(end - plat_ms(&b->net)) <= 0) { note(b, OCA_EV_NOTE, "no free worker for the catalog"); return -1; }
    }
    job(b, i, "tools/list", NULL, NULL);
    for (;;) {
        oca_result r;
        LOCK(b);
        k = b->wk[i].done;
        r = b->wk[i].res;
        UNLOCK(b);
        if (k) {
            LOCK(b);
            b->wk[i].done = 0;
            UNLOCK(b);
            if (r.outcome != OCA_R_OK || r.kind != OCA_K_RESULT) {
                char t[120];
                snprintf(t, sizeof t, "the native endpoint did not list its tools (%s)", oca_outcome_name(r.outcome));
                note(b, OCA_EV_NOTE, t);
                return -1;
            }
            k = oca_set_catalog(&b->core, b->wk[i].answer, r.len, b->cfg.tools);
            if (k <= 0) { note(b, OCA_EV_NOTE, k < 0 ? "the native tools/list was not a list" : "none of the selected tools is offered"); return -1; }
            return 0;
        }
        if (QUIT(b)) return -1;
        idle(b, 50);
    }
}

static void urlenc(char *out, size_t cap, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == '/')
            out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
    }
    out[o] = 0;
}

int oca_bridge_run(oca_bridge *b, const oca_cfg *cfg)
{
    oca_ops ops = { op_send, op_submit, op_cancel, op_event, op_ms, NULL };
    long delay = 500;
    int i;
    char dir[600], t[200];
    b->cfg = *cfg;
    b->ws.fd = -1;
    if (!plat_init(&b->net)) return -1;
    ops.ctx = b;
    oca_init(&b->core, &ops, "aros-mcp-bridge", "0.1");
    snprintf(b->host, sizeof b->host, "%u.%u.%u.%u:%u", (unsigned)(cfg->engine_ip >> 24), (unsigned)(cfg->engine_ip >> 16 & 255),
             (unsigned)(cfg->engine_ip >> 8 & 255), (unsigned)(cfg->engine_ip & 255), (unsigned)cfg->engine_port);
    b->auth[0] = 0;
    if (cfg->password && *cfg->password) {
        char cred[160];
        int n = snprintf(cred, sizeof cred, "opencode:%s", cfg->password);
        if (n > 0 && (size_t)n < sizeof cred && 6 + 4 * ((size_t)n + 2) / 3 + 1 < sizeof b->auth) {
            memcpy(b->auth, "Basic ", 6);
            oca_b64((const unsigned char *)cred, (size_t)n, b->auth + 6);
        }
    }
    dir[0] = 0;
    if (cfg->dir && *cfg->dir) urlenc(dir, sizeof dir, cfg->dir);
    snprintf(b->path, sizeof b->path, "/api/experimental/client-mcp?name=%s%s%s", cfg->name, dir[0] ? "&location%5Bdirectory%5D=" : "", dir);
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
        int rc;
        if (cfg->max_connects && b->connects >= (unsigned long)cfg->max_connects) break;
        note(b, OCA_EV_STATE, "listing the native tools");
        if (catalog(b)) {
            if (QUIT(b)) break;
            snprintf(t, sizeof t, "retrying in %ld ms", delay);
            note(b, OCA_EV_STATE, t);
            if (idle(b, delay)) break;
            delay = delay * 2 > 10000 ? 10000 : delay * 2;
            continue;
        }
        note(b, OCA_EV_STATE, "connecting");
        b->connects++;
        rc = oca_ws_connect(&b->ws, &b->net, cfg->engine_ip, cfg->engine_port, b->host, b->path, b->auth[0] ? b->auth : NULL, 10000);
        if (rc) {
            if (rc == -2) break;
            snprintf(t, sizeof t, "not attached: %s; retrying in %ld ms", b->ws.why, delay);
            note(b, OCA_EV_STATE, t);
            if (idle(b, delay)) break;
            delay = delay * 2 > 10000 ? 10000 : delay * 2;
            continue;
        }
        oca_opened(&b->core);
        note(b, OCA_EV_STATE, "connected");
        for (;;) {                              /* one connection */
            fd_set r, w;
            int bits, ended = 0;
            service(b);
            if (QUIT(b) || b->ws.state != OCA_WS_OPEN) break;
            if (b->core.initialized) delay = 500;
            FD_ZERO(&r); FD_ZERO(&w);
            FD_SET(b->ws.fd, &r);
            bits = plat_select(&b->net, b->ws.fd + 1, &r, &w, 250);
            if (bits & PLAT_BREAK) break;
            if (b->ws.fd >= 0 && FD_ISSET(b->ws.fd, &r) && oca_ws_fill(&b->ws) < 0) ended = 1;
            for (;;) {
                const char *m;
                size_t n;
                int k = oca_ws_next(&b->ws, &m, &n);
                if (k == 1) { oca_message(&b->core, m, n); continue; }
                if (k < 0) ended = 1;
                break;
            }
            if (ended) break;
        }
        oca_closed(&b->core);                   /* running calls: cancelled, answers dropped */
        snprintf(t, sizeof t, "disconnected: %s (close %u)", b->ws.why[0] ? b->ws.why : "closed here", (unsigned)b->ws.close_code);
        oca_ws_close(&b->ws, 1001);
        note(b, OCA_EV_STATE, t);
        if (QUIT(b)) break;
        snprintf(t, sizeof t, "reconnecting in %ld ms", delay);
        note(b, OCA_EV_STATE, t);
        if (idle(b, delay)) break;
        delay = delay * 2 > 10000 ? 10000 : delay * 2;
    }
    /* Quit: cancel what runs, let the runs end (each bounded), record them, then join. */
    note(b, OCA_EV_STATE, "stopping");
    if (b->ws.state != OCA_WS_CLOSED) { oca_closed(&b->core); oca_ws_close(&b->ws, 1001); }
    for (i = 0; i < OCA_SLOTS; i++) if (b->core.slot[i].state == OCA_RUNNING) oca_cancel_local(&b->core, i);
    for (;;) {
        int busy = 0;
        service(b);
        LOCK(b);
        for (i = 0; i < OCA_SLOTS; i++) busy |= b->core.slot[i].state == OCA_RUNNING || b->wk[i].has_job;
        UNLOCK(b);
        if (!busy) break;
        plat_sleep(20);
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
