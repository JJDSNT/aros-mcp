/* oca_multi - see oca_multi.h. */
#include "oca_multi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOCK(m) (m)->net.ops.lock((m)->net.ops.ctx)
#define UNLOCK(m) (m)->net.ops.unlock((m)->net.ops.ctx)
#define QUIT(m) __atomic_load_n(&(m)->quit, __ATOMIC_ACQUIRE)
#define UP(m) __atomic_load_n(&(m)->up, __ATOMIC_ACQUIRE)

/* Incoming messages up to the largest request the core takes, a few unread (as oca_bridge). */
#define LINK_MAX (OCA_ARGS_MAX + 8192)
#define LINK_QUEUE 8

struct oca_att {
    oca_multi *m;
    int index, state, hub, linked;
    char name[MCP_HUB_NAME], tools[OCA_MULTI_TOOLS], why[200];
    unsigned cat_gen;               /* the hub's catalog generation the core holds; 0 none */
    int req[OCA_SLOTS];             /* the hub's request of each slot, -1 none */
    long delay;
    uint32_t next;                  /* BACKOFF: when to open the link again */
    unsigned long connects;
    oca_core core;
    oca_link link;
};

size_t oca_att_size(void) { return sizeof(oca_att); }

const char *oca_att_state_name(int s)
{
    static const char *const n[] = { "free", "waiting for its server", "connecting", "attached", "backing off", "stopped", "removing" };
    return s >= 0 && s <= OCA_A_REMOVING ? n[s] : "?";
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

static void emit(oca_multi *m, oca_att *a, int kind, int state, const char *text)
{
    oca_mevent me;
    memset(&me, 0, sizeof me);
    me.att = a->name;
    me.index = a->index;
    me.state = state;
    me.e.kind = kind;
    me.e.slot = -1;
    me.e.gen = a->core.gen;
    me.e.text = text;
    if (m->cfg.event) m->cfg.event(m->cfg.event_ctx, &me);
}

static void set_state(oca_att *a, int state, const char *why)
{
    char t[240];
    a->state = state;
    snprintf(a->why, sizeof a->why, "%s", why ? why : "");
    snprintf(t, sizeof t, "%s%s%s", oca_att_state_name(state), a->why[0] ? ": " : "", a->why);
    emit(a->m, a, OCA_MEV_ATT, state, t);
}

/* ---- an attachment's core, in the net task ---- */

static int op_send(void *ctx, const char *text, size_t n) { return oca_link_send(&((oca_att *)ctx)->link, text, n); }

static int op_submit(void *ctx, int slot)
{
    oca_att *a = ctx;
    oca_slot *s = &a->core.slot[slot];
    int why, k = mcp_hub_call(a->m->hub, a->hub, s->tool, s->args, (void *)(intptr_t)(a->index << 8 | slot), &why);
    if (k < 0) return -1;           /* the core answers: not started, nothing sent */
    a->req[slot] = k;
    return 0;
}

static void op_cancel(void *ctx, int slot)
{
    oca_att *a = ctx;
    if (a->req[slot] >= 0) mcp_hub_cancel(a->m->hub, a->req[slot]);
}

static void op_event(void *ctx, const oca_event *e)
{
    oca_att *a = ctx;
    oca_mevent me;
    memset(&me, 0, sizeof me);
    me.att = a->name;
    me.index = a->index;
    me.state = a->state;
    me.e = *e;
    if (a->m->cfg.event) a->m->cfg.event(a->m->cfg.event_ctx, &me);
}

static uint32_t op_ms(void *ctx) { return plat_ms(&((oca_att *)ctx)->m->net); }

static void wake(void *ctx)                     /* on an oc_ws task */
{
    oca_multi *m = ctx;
    m->net.ops.wake_owner(m->net.ops.ctx);
}

/* ---- the hub's events ---- */

static oca_att *by_hub(oca_multi *m, int id)
{
    int i;
    for (i = 0; i < MCP_HUB_MAX; i++)
        if (m->att[i] && m->att[i]->hub == id) return m->att[i];
    return NULL;
}

static void on_hub(void *ctx, const mcp_hub_event *e)
{
    oca_multi *m = ctx;
    oca_att *a;
    if (e->kind == MCP_HUB_EV_DONE) {
        int idx = (int)((intptr_t)e->user >> 8), slot = (int)((intptr_t)e->user & 255);
        a = idx >= 0 && idx < MCP_HUB_MAX ? m->att[idx] : NULL;
        if (!a || slot < 0 || slot >= OCA_SLOTS || a->req[slot] != e->req) return;
        a->req[slot] = -1;
        /* the numbers are mcp.library's in both: outcome, kind, effect */
        oca_done(&a->core, slot, e->outcome, e->kind_of, e->effect, e->answer, e->len);
        return;
    }
    if (!(a = by_hub(m, e->server))) return;
    if (e->kind == MCP_HUB_EV_STATE) {
        char t[240];
        snprintf(t, sizeof t, "server %s: %s", mcp_hub_state_name(e->state), e->text ? e->text : "");
        emit(m, a, OCA_MEV_SERVER, e->state, t);
    } else if (e->kind == MCP_HUB_EV_REMOVED)
        a->hub = -1;                /* the attachment's block goes once its link is closed */
}

/* ---- attachments ---- */

static void close_link(oca_att *a, const char *why)
{
    int k;
    if (!a->linked) return;
    if (a->core.open) oca_closed(&a->core);     /* running calls cancelled, their answers dropped */
    for (k = 0; k < OCA_SLOTS; k++)
        if (a->req[k] >= 0) mcp_hub_cancel(a->m->hub, a->req[k]);
    oca_link_close(&a->link);                   /* joins its oc_ws task */
    a->linked = 0;
    if (why) emit(a->m, a, OCA_EV_STATE, a->state, why);
}

static void open_link(oca_att *a)
{
    oca_multi *m = a->m;
    a->connects++;
    if (oca_link_open(&a->link, m->cfg.engine, a->name, m->cfg.dir, m->cfg.password, m->cfg.engine_ca, LINK_MAX, LINK_QUEUE,
                      wake, m)) {
        set_state(a, OCA_A_STOPPED, "no memory for the engine's link");
        return;
    }
    a->linked = 1;
    set_state(a, OCA_A_CONNECTING, NULL);
}

static void backoff(oca_att *a, const char *why)
{
    char t[200];
    a->next = plat_ms(&a->m->net) + (uint32_t)a->delay;
    snprintf(t, sizeof t, "%.150s; again in %ld ms", why, a->delay);
    a->delay = a->delay * 2 > 10000 ? 10000 : a->delay * 2;
    set_state(a, OCA_A_BACKOFF, t);
}

/* One attachment's turn: follows its server, its catalog and its link. Its next deadline, or -1. */
static long step(oca_att *a)
{
    oca_multi *m = a->m;
    mcp_hub_info in;
    const char *msg;
    size_t n;
    int k;
    if (a->state == OCA_A_REMOVING || a->state == OCA_A_STOPPED) return -1;
    if (a->hub < 0 || mcp_hub_info_of(m->hub, a->hub, &in)) return -1;
    if (in.state != MCP_HUB_S_READY) {
        if (a->linked) close_link(a, "detached: its server is not ready");
        if (a->state != OCA_A_WAITING || strcmp(a->why, in.why)) set_state(a, OCA_A_WAITING, in.why);   /* its reason too */
        return -1;
    }
    if (in.gen != a->cat_gen) {             /* a new catalog: this attachment alone reconnects */
        const char *cat;
        size_t len;
        int kept;
        if (a->linked) close_link(a, "detached: its server listed its tools again");
        a->cat_gen = in.gen;
        if (mcp_hub_catalog(m->hub, a->hub, &cat, &len) || (kept = oca_set_catalog(&a->core, cat, len, a->tools)) <= 0) {
            a->cat_gen = 0;
            set_state(a, OCA_A_STOPPED, "none of the selected tools is offered by its server");
            return -1;
        }
        a->delay = 500;
        a->next = plat_ms(&m->net);
    }
    if (!a->linked) {
        int32_t left = (int32_t)(a->next - plat_ms(&m->net));
        if (a->state == OCA_A_BACKOFF && left > 0) return left;
        open_link(a);
        if (!a->linked) return -1;
    }
    while ((k = oca_link_next(&a->link, &msg, &n)) == 1) {
        if (!a->core.open) { oca_opened(&a->core); set_state(a, OCA_A_ATTACHED, NULL); }
        oca_message(&a->core, msg, n);
    }
    if (k == 0 && a->link.open && !a->core.open) { oca_opened(&a->core); set_state(a, OCA_A_ATTACHED, NULL); }
    if (a->core.initialized) a->delay = 500;
    if (k < 0) {                            /* the engine's link ended */
        char t[240];
        long status = a->link.status;
        snprintf(t, sizeof t, "%s", a->link.why[0] ? a->link.why : "closed");
        close_link(a, NULL);
        if (status == 401) { set_state(a, OCA_A_STOPPED, "the engine refused the credentials (HTTP 401); not retried"); return -1; }
        if (status) snprintf(t, sizeof t, "the engine answered HTTP %ld", status);
        backoff(a, t);
        return a->delay;
    }
    return -1;
}

static void add_att(oca_multi *m, oca_multi_cmd *c)
{
    oca_att *a;
    const char *why = NULL;
    int i, slot = -1;
    oca_mevent me;
    char t[240];
    for (i = 0; i < MCP_HUB_MAX; i++) if (!m->att[i]) { slot = i; break; }
    memset(&me, 0, sizeof me);
    me.att = c->cfg.name;
    me.index = -1;
    me.e.kind = OCA_MEV_ATT;
    me.state = OCA_A_STOPPED;
    me.e.text = t;
    if (slot < 0 || !(a = calloc(1, sizeof *a))) {
        snprintf(t, sizeof t, "not added: %s", slot < 0 ? "no room for another attachment" : "no memory");
        if (m->cfg.event) m->cfg.event(m->cfg.event_ctx, &me);
        return;
    }
    a->m = m;
    a->index = slot;
    a->hub = -1;
    snprintf(a->name, sizeof a->name, "%s", c->cfg.name);
    snprintf(a->tools, sizeof a->tools, "%s", c->cfg.tools ? c->cfg.tools : "");
    for (i = 0; i < OCA_SLOTS; i++) a->req[i] = -1;
    {
        oca_ops ops = { op_send, op_submit, op_cancel, op_event, op_ms, a };
        oca_init(&a->core, &ops, "aros-mcp-bridge", "0.1");
        a->core.all_ok = 1;         /* a remote server's own catalog: "*" may take it whole (bounded) */
    }
    c->cfg.server.name = a->name;
    if ((a->hub = mcp_hub_add(m->hub, &c->cfg.server, &why)) < 0) {
        snprintf(t, sizeof t, "not added: %s", why ? why : "refused");
        if (m->cfg.event) m->cfg.event(m->cfg.event_ctx, &me);
        free(a);
        return;
    }
    a->delay = 500;
    m->att[slot] = a;
    m->bytes += sizeof *a;
    set_state(a, OCA_A_WAITING, "listing its server's tools");
}

static void free_att(oca_multi *m, oca_att *a)
{
    oca_mevent me;
    char name[MCP_HUB_NAME];
    int idx = a->index;
    memcpy(name, a->name, sizeof name);
    m->att[idx] = NULL;
    m->bytes -= sizeof *a;
    free(a);
    memset(&me, 0, sizeof me);
    me.att = name;
    me.index = idx;
    me.e.kind = OCA_MEV_REMOVED;
    me.e.slot = -1;
    me.e.text = "removed";
    if (m->cfg.event) m->cfg.event(m->cfg.event_ctx, &me);
}

static void commands(oca_multi *m, int drop)
{
    oca_multi_cmd local[OCA_MULTI_CMDS];
    int n, i, j;
    LOCK(m);
    n = m->ncmd;
    memcpy(local, m->cmd, (size_t)n * sizeof *local);
    wipe(m->cmd, sizeof m->cmd);
    m->ncmd = 0;
    UNLOCK(m);
    for (i = 0; i < n; i++) {
        oca_multi_cmd *c = &local[i];
        /* the copies' pointers moved with the struct: point them at this copy */
        c->cfg.name = c->nbuf;
        c->cfg.tools = c->tbuf;
        c->cfg.server.path = c->path[0] ? c->path : NULL;
        c->cfg.server.host = c->host[0] ? c->host : NULL;
        c->cfg.server.tls_name = c->tname[0] ? c->tname : NULL;
        c->cfg.server.token = c->token[0] ? c->token : NULL;
        c->cfg.server.tls_ca = c->ca;
        if (drop) ;
        else if (c->kind == 1) {
            for (j = 0; j < MCP_HUB_MAX; j++)
                if (m->att[j] && !strcmp(m->att[j]->name, c->nbuf)) break;
            if (j < MCP_HUB_MAX) {
                oca_mevent me;
                memset(&me, 0, sizeof me);
                me.att = c->nbuf;
                me.index = j;
                me.e.kind = OCA_MEV_ATT;
                me.state = m->att[j]->state;
                me.e.text = "not added: an attachment of that name is already there";
                if (m->cfg.event) m->cfg.event(m->cfg.event_ctx, &me);
            } else
                add_att(m, c);
        } else if (c->kind == 2) {
            for (j = 0; j < MCP_HUB_MAX; j++)
                if (m->att[j] && !strcmp(m->att[j]->name, c->nbuf) && m->att[j]->state != OCA_A_REMOVING) {
                    oca_att *a = m->att[j];
                    close_link(a, NULL);
                    set_state(a, OCA_A_REMOVING, NULL);
                    if (a->hub >= 0) mcp_hub_remove(m->hub, a->hub);
                }
        }
        if (c->ca) { wipe(c->ca, strlen(c->ca)); free(c->ca); }
        wipe(c->token, sizeof c->token);
    }
    wipe(local, sizeof local);
}

int oca_multi_run(oca_multi *m, const oca_multi_cfg *cfg)
{
    const char *why;
    int i;
    m->cfg = *cfg;
    if (!m->cfg.max_servers) m->cfg.max_servers = MCP_HUB_DEFAULT;
    if (!m->cfg.workers) m->cfg.workers = 2;
    if (!plat_init(&m->net)) return -1;
    if (!(m->hubmem = malloc(mcp_hub_size()))) { plat_done(&m->net); return -1; }
    if ((why = mcp_hub_init(m->hubmem, mcp_hub_size(), &m->net, m->cfg.max_servers, m->cfg.workers, on_hub, m, &m->hub)) != NULL) {
        free(m->hubmem);
        plat_done(&m->net);
        return -1;
    }
    __atomic_store_n(&m->up, 1, __ATOMIC_RELEASE);
    while (!QUIT(m)) {
        fd_set r, w;
        long wait;
        commands(m, 0);
        wait = mcp_hub_service(m->hub);
        for (i = 0; i < MCP_HUB_MAX; i++) {
            oca_att *a = m->att[i];
            long d;
            if (!a) continue;
            if (a->state == OCA_A_REMOVING) {
                if (a->hub < 0) free_att(m, a);
                continue;
            }
            d = step(a);
            if (d >= 0 && (wait < 0 || d < wait)) wait = d;
        }
        FD_ZERO(&r);
        FD_ZERO(&w);
        if (plat_select(&m->net, 0, &r, &w, wait) & PLAT_BREAK) break;
    }
    /* Quit: every link closed (its calls cancelled), the hub stopped (runs end, workers joined). */
    LOCK(m);
    __atomic_store_n(&m->quit, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&m->up, 0, __ATOMIC_RELEASE);
    UNLOCK(m);
    commands(m, 1);                         /* none taken now: only their copies wiped */
    for (i = 0; i < MCP_HUB_MAX; i++)
        if (m->att[i]) close_link(m->att[i], NULL);
    mcp_hub_stop(m->hub);
    for (i = 0; i < MCP_HUB_MAX; i++)
        if (m->att[i]) free_att(m, m->att[i]);
    free(m->hubmem);
    m->hub = NULL;
    plat_done(&m->net);
    return 0;
}

/* ---- commands, from any task ---- */

static int fits(const char *s, size_t cap) { return !s || strlen(s) < cap; }

static int post(oca_multi *m, oca_multi_cmd *c)
{
    int ok = 0;
    if (!UP(m)) return -1;
    LOCK(m);
    if (UP(m) && m->ncmd < OCA_MULTI_CMDS) {
        m->cmd[m->ncmd++] = *c;
        ok = 1;
        m->net.ops.wake_owner(m->net.ops.ctx);
    }
    UNLOCK(m);
    wipe(c->token, sizeof c->token);
    return ok ? 0 : -1;
}

int oca_multi_add(oca_multi *m, const oca_att_cfg *a)
{
    oca_multi_cmd c;
    const mcp_hub_server *s = &a->server;
    memset(&c, 0, sizeof c);
    if (!a->name || !fits(a->name, sizeof c.nbuf) || !fits(a->tools, sizeof c.tbuf) || !fits(s->path, sizeof c.path) ||
        !fits(s->host, sizeof c.host) || !fits(s->tls_name, sizeof c.tname) || !fits(s->token, sizeof c.token) ||
        (s->tls_ca && strlen(s->tls_ca) >= MCP_HUB_CA_MAX))
        return -1;
    c.kind = 1;
    c.cfg = *a;
    snprintf(c.nbuf, sizeof c.nbuf, "%s", a->name);
    snprintf(c.tbuf, sizeof c.tbuf, "%s", a->tools ? a->tools : "");
    if (s->path) snprintf(c.path, sizeof c.path, "%s", s->path);
    if (s->host) snprintf(c.host, sizeof c.host, "%s", s->host);
    if (s->tls_name) snprintf(c.tname, sizeof c.tname, "%s", s->tls_name);
    if (s->token) snprintf(c.token, sizeof c.token, "%s", s->token);
    if (s->tls_ca) {
        size_t n = strlen(s->tls_ca) + 1;
        if (!(c.ca = malloc(n))) { wipe(c.token, sizeof c.token); return -1; }
        memcpy(c.ca, s->tls_ca, n);
    }
    if (post(m, &c)) { free(c.ca); return -1; }
    return 0;
}

int oca_multi_remove(oca_multi *m, const char *name)
{
    oca_multi_cmd c;
    memset(&c, 0, sizeof c);
    if (!name || !fits(name, sizeof c.nbuf)) return -1;
    c.kind = 2;
    snprintf(c.nbuf, sizeof c.nbuf, "%s", name);
    return post(m, &c);
}

int oca_multi_quit(oca_multi *m)
{
    __atomic_store_n(&m->quit, 1, __ATOMIC_RELEASE);
    if (!UP(m)) return 0;
    LOCK(m);
    if (UP(m)) plat_stop(&m->net);
    UNLOCK(m);
    return 1;
}

int oca_multi_up(oca_multi *m) { return UP(m); }
