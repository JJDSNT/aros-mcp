/* oca_core - see oca_core.h. */
#include "oca_core.h"
#include <stdio.h>
#include <string.h>

static const char *const outcome_names[] = {
    "none", "ok", "connect", "timeout", "cancelled", "closed", "protocol", "limit", "badargs", "busy",
    "nonet", "rejected", "nodnssd", "tls", "stale", "era", "auth"
};

const char *oca_outcome_name(int o)
{
    return o >= 0 && o < (int)(sizeof outcome_names / sizeof *outcome_names) ? outcome_names[o] : "?";
}

static void ev(oca_core *c, int kind, int slot, const char *text)
{
    oca_event e;
    memset(&e, 0, sizeof e);
    e.kind = kind;
    e.slot = slot;
    e.gen = c->gen;
    e.text = text;
    if (slot >= 0) {
        e.gen = c->slot[slot].gen;
        e.tool = c->slot[slot].tool;
        e.id = c->slot[slot].id;
        e.session = c->slot[slot].session;
    }
    if (c->ops.event) c->ops.event(c->ops.ctx, &e);
}

void oca_init(oca_core *c, const oca_ops *ops, const char *name, const char *version)
{
    memset(c, 0, sizeof *c);
    c->ops = *ops;
    c->name = name;
    c->version = version;
    memcpy(c->catalog, "[]", 3);
    c->catlen = 2;
}

static int selected(const char *sel, const char *name, size_t n)
{
    while (sel && *sel) {
        const char *e = strchr(sel, ',');
        size_t k = e ? (size_t)(e - sel) : strlen(sel);
        if (k == n && !memcmp(sel, name, n)) return 1;
        sel = e ? e + 1 : NULL;
    }
    return 0;
}

int oca_set_catalog(oca_core *c, const char *result, size_t n, const char *selection)
{
    mcp_doc d;
    int tools, i, kept = 0;
    size_t len = 1;
    char note[160];
    if (mcp_json_parse(result, n, c->nodes, (int)(sizeof c->nodes / sizeof *c->nodes), &d) != MCP_JSON_OK ||
        d.nodes[0].type != MCP_J_OBJ || (tools = mcp_json_get(&d, 0, "tools")) < 0 || d.nodes[tools].type != MCP_J_ARR)
        return -1;
    c->catalog[0] = '[';
    c->ntools = 0;
    for (i = tools + 1; i < d.nodes[tools].end; i = d.nodes[i].end) {
        int nm = d.nodes[i].type == MCP_J_OBJ ? mcp_json_get(&d, i, "name") : -1;
        char name[OCA_TOOL_MAX + 1];
        long k;
        mcp_span raw;
        if (nm < 0 || d.nodes[nm].type != MCP_J_STR) continue;
        k = mcp_json_str_copy(&d, nm, name, OCA_TOOL_MAX);
        if (k < 0) continue;
        name[k] = 0;
        if (!(c->all_ok && selection && !strcmp(selection, "*")) && !selected(selection, name, (size_t)k)) continue;
        if (c->ntools >= OCA_NAMES_MAX) {
            snprintf(note, sizeof note, "at most %d tools: %s left out", OCA_NAMES_MAX, name);
            ev(c, OCA_EV_NOTE, -1, note);
            continue;
        }
        raw = mcp_json_raw(&d, i);
        if (len + raw.n + 2 > sizeof c->catalog) {
            snprintf(note, sizeof note, "catalog full: %s left out", name);
            ev(c, OCA_EV_NOTE, -1, note);
            continue;
        }
        if (kept++) c->catalog[len++] = ',';
        memcpy(c->catalog + len, raw.p, raw.n);
        len += raw.n;
        memcpy(c->names[c->ntools++], name, (size_t)k + 1);
    }
    c->catalog[len++] = ']';
    c->catalog[len] = 0;
    c->catlen = len;
    {                                       /* selected names the endpoint did not list */
        const char *s = c->all_ok && selection && !strcmp(selection, "*") ? NULL : selection;
        while (s && *s) {
            const char *e = strchr(s, ',');
            size_t k = e ? (size_t)(e - s) : strlen(s);
            int found = 0;
            for (i = 0; i < c->ntools; i++)
                if (strlen(c->names[i]) == k && !memcmp(c->names[i], s, k)) found = 1;
            if (!found && k) {
                snprintf(note, sizeof note, "selected tool not offered by the native endpoint: %.*s", (int)k, s);
                ev(c, OCA_EV_NOTE, -1, note);
            }
            s = e ? e + 1 : NULL;
        }
    }
    ev(c, OCA_EV_CATALOG, -1, c->catalog);
    return kept;
}

void oca_opened(oca_core *c)
{
    c->gen++;
    c->open = 1;
    c->initialized = 0;
}

void oca_closed(oca_core *c)
{
    int i;
    c->open = 0;
    for (i = 0; i < OCA_SLOTS; i++)
        if (c->slot[i].state == OCA_RUNNING && c->slot[i].gen == c->gen && !c->slot[i].local_cancelled) {
            c->slot[i].local_cancelled = 1;     /* its answer can no longer be given */
            if (c->ops.cancel) c->ops.cancel(c->ops.ctx, i);
        }
}

static void send(oca_core *c, mcp_writer *w)
{
    if (w->err || !w->done) { ev(c, OCA_EV_NOTE, -1, "an answer did not fit; not sent"); return; }
    if (c->ops.send(c->ops.ctx, w->buf, w->len)) ev(c, OCA_EV_NOTE, -1, "sending to the engine failed");
}

static void head(mcp_writer *w, oca_core *c, mcp_span id)
{
    mcp_w_init(w, c->out, sizeof c->out);
    mcp_w_obj(w);
    mcp_w_key(w, "jsonrpc");
    mcp_w_cstr(w, "2.0");
    mcp_w_key(w, "id");
    mcp_w_raw(w, id);
}

static void error(oca_core *c, mcp_span id, int code, const char *msg, const char *effect, const char *outcome)
{
    mcp_writer w;
    head(&w, c, id);
    mcp_w_key(&w, "error");
    mcp_w_obj(&w);
    mcp_w_key(&w, "code");
    mcp_w_int(&w, code);
    mcp_w_key(&w, "message");
    mcp_w_cstr(&w, msg);
    if (effect) {
        mcp_w_key(&w, "data");
        mcp_w_obj(&w);
        mcp_w_key(&w, "effect");
        mcp_w_cstr(&w, effect);
        if (outcome) { mcp_w_key(&w, "outcome"); mcp_w_cstr(&w, outcome); }
        mcp_w_obj_end(&w);
    }
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    send(c, &w);
}

static const char *const versions[] = { "2025-11-25", "2025-06-18", "2025-03-26" };

static void initialize(oca_core *c, const mcp_doc *d, int params, mcp_span id)
{
    mcp_writer w;
    const char *v = versions[0];
    int pv = params >= 0 ? mcp_json_get(d, params, "protocolVersion") : -1;
    size_t i;
    for (i = 0; pv >= 0 && i < sizeof versions / sizeof *versions; i++)
        if (mcp_json_str_eq(d, pv, versions[i], strlen(versions[i]))) v = versions[i];
    head(&w, c, id);
    mcp_w_key(&w, "result");
    mcp_w_obj(&w);
    mcp_w_key(&w, "protocolVersion");
    mcp_w_cstr(&w, v);
    mcp_w_key(&w, "capabilities");
    mcp_w_obj(&w);
    mcp_w_key(&w, "tools");
    mcp_w_obj(&w);                          /* frozen per connection: no listChanged */
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    mcp_w_key(&w, "serverInfo");
    mcp_w_obj(&w);
    mcp_w_key(&w, "name");
    mcp_w_cstr(&w, c->name);
    mcp_w_key(&w, "version");
    mcp_w_cstr(&w, c->version);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    send(c, &w);
}

static void tools_list(oca_core *c, mcp_span id)
{
    mcp_writer w;
    mcp_span cat = { c->catalog, c->catlen };
    head(&w, c, id);
    mcp_w_key(&w, "result");
    mcp_w_obj(&w);
    mcp_w_key(&w, "tools");
    mcp_w_raw(&w, cat);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    send(c, &w);
}

static void tools_call(oca_core *c, const mcp_doc *d, int params, mcp_span id)
{
    int nm = params >= 0 && d->nodes[params].type == MCP_J_OBJ ? mcp_json_get(d, params, "name") : -1;
    int args = params >= 0 && d->nodes[params].type == MCP_J_OBJ ? mcp_json_get(d, params, "arguments") : -1;
    int meta = params >= 0 && d->nodes[params].type == MCP_J_OBJ ? mcp_json_get(d, params, "_meta") : -1;
    char name[OCA_TOOL_MAX + 1], msg[160];
    long k = -1;
    int i, s = -1;
    oca_slot *sl;
    mcp_span a = { "{}", 2 };
    if (nm >= 0 && d->nodes[nm].type == MCP_J_STR) k = mcp_json_str_copy(d, nm, name, OCA_TOOL_MAX);
    if (k >= 0) name[k] = 0;
    for (i = 0; k >= 0 && i < c->ntools; i++)
        if (!strcmp(c->names[i], name)) break;
    if (k < 0 || i == c->ntools) {
        snprintf(msg, sizeof msg, "Unknown tool: %s", k >= 0 ? name : "?");
        error(c, id, -32602, msg, NULL, NULL);
        return;
    }
    if (args >= 0) {
        if (d->nodes[args].type != MCP_J_OBJ) { error(c, id, -32602, "arguments must be an object", "none", NULL); return; }
        a = mcp_json_raw(d, args);
    }
    if (a.n > OCA_ARGS_MAX) { error(c, id, -32602, "arguments too large for the AROS bridge; nothing was sent", "none", NULL); return; }
    if (id.n > OCA_ID_MAX) { error(c, id, -32600, "request id too long", NULL, NULL); return; }
    for (i = 0; i < OCA_SLOTS; i++)
        if (c->slot[i].state == OCA_FREE) { s = i; break; }
    if (s < 0) {                            /* refused here: nothing reaches the native endpoint */
        oca_event e;
        char idb[OCA_ID_MAX + 1];
        c->busy++;
        memcpy(idb, id.p, id.n);
        idb[id.n] = 0;
        memset(&e, 0, sizeof e);
        e.kind = OCA_EV_REFUSED;
        e.slot = -1;
        e.gen = c->gen;
        e.outcome = OCA_R_BUSY;
        e.effect = OCA_F_NONE;
        e.occupied = OCA_SLOTS;
        e.reason = "busy";
        e.id = idb;
        e.tool = name;
        if (c->ops.event) c->ops.event(c->ops.ctx, &e);
        error(c, id, -32003, "the AROS bridge is busy (all calls running); nothing was sent", "none", "busy");
        return;
    }
    sl = &c->slot[s];
    memset(sl, 0, sizeof *sl);
    sl->state = OCA_RUNNING;
    sl->gen = c->gen;
    memcpy(sl->id, id.p, id.n);
    memcpy(sl->tool, name, (size_t)k + 1);
    memcpy(sl->args, a.p, a.n);
    if (meta >= 0 && d->nodes[meta].type == MCP_J_OBJ) {
        int sid = mcp_json_get(d, meta, "ai.opencode/sessionID");
        long n = sid >= 0 && d->nodes[sid].type == MCP_J_STR ? mcp_json_str_copy(d, sid, sl->session, OCA_SESSION_MAX) : -1;
        if (n >= 0) sl->session[n] = 0;
    }
    sl->started = c->ops.ms ? c->ops.ms(c->ops.ctx) : 0;
    c->calls++;
    ev(c, OCA_EV_CALL, s, NULL);
    if (c->ops.submit(c->ops.ctx, s)) {
        sl->state = OCA_FREE;
        error(c, id, -32001, "the AROS bridge could not start the call; nothing was sent", "none", "nonet");
    }
}

void oca_message(oca_core *c, const char *text, size_t n)
{
    mcp_doc d;
    int method, idn, params;
    mcp_span id;
    char note[96];
    if (mcp_json_parse(text, n, c->nodes, (int)(sizeof c->nodes / sizeof *c->nodes), &d) != MCP_JSON_OK ||
        d.nodes[0].type != MCP_J_OBJ) {
        c->malformed++;
        ev(c, OCA_EV_NOTE, -1, "a malformed message from the engine, ignored");
        return;
    }
    method = mcp_json_get(&d, 0, "method");
    idn = mcp_json_get(&d, 0, "id");
    params = mcp_json_get(&d, 0, "params");
    if (method < 0 || d.nodes[method].type != MCP_J_STR) return;   /* a response: we ask nothing */
    if (idn < 0) {                                                  /* notifications */
        if (mcp_json_str_eq(&d, method, "notifications/initialized", 25)) {
            c->initialized = 1;
            ev(c, OCA_EV_STATE, -1, "attached");
        } else if (mcp_json_str_eq(&d, method, "notifications/cancelled", 23) && params >= 0) {
            int rq = mcp_json_get(&d, params, "requestId"), i;
            mcp_span r;
            if (rq < 0) return;
            r = mcp_json_raw(&d, rq);
            for (i = 0; i < OCA_SLOTS; i++) {
                oca_slot *s = &c->slot[i];
                if (s->state == OCA_RUNNING && s->gen == c->gen && strlen(s->id) == r.n && !memcmp(s->id, r.p, r.n) &&
                    !s->engine_cancelled) {
                    s->engine_cancelled = 1;
                    c->ops.cancel(c->ops.ctx, i);
                    ev(c, OCA_EV_NOTE, i, "the engine cancelled the call");
                }
            }
        }
        return;
    }
    if (d.nodes[idn].type != MCP_J_STR && d.nodes[idn].type != MCP_J_NUM) return;
    id = mcp_json_raw(&d, idn);
    if (mcp_json_str_eq(&d, method, "initialize", 10)) initialize(c, &d, params, id);
    else if (mcp_json_str_eq(&d, method, "ping", 4)) {
        mcp_writer w;
        head(&w, c, id);
        mcp_w_key(&w, "result");
        mcp_w_obj(&w);
        mcp_w_obj_end(&w);
        mcp_w_obj_end(&w);
        send(c, &w);
    } else if (mcp_json_str_eq(&d, method, "tools/list", 10)) tools_list(c, id);
    else if (mcp_json_str_eq(&d, method, "tools/call", 10)) tools_call(c, &d, params, id);
    else {
        long k = mcp_json_str_copy(&d, method, note + 18, 60);
        memcpy(note, "Method not found: ", 18);
        note[18 + (k > 0 ? k : 0)] = 0;
        error(c, id, -32601, note, NULL, NULL);
    }
}

void oca_done(oca_core *c, int slot, int outcome, int kind, int effect, const char *answer, size_t n)
{
    oca_slot *s;
    oca_event e;
    char msg[200];
    mcp_span id;
    int delivered = 0;
    if (slot < 0 || slot >= OCA_SLOTS || c->slot[slot].state != OCA_RUNNING) return;
    s = &c->slot[slot];
    id.p = s->id;
    id.n = strlen(s->id);
    if (s->gen != c->gen || !c->open) {
        c->undeliverable++;                 /* its connection is gone: dropped, never replayed */
    } else if (s->engine_cancelled) {
        c->cancelled++;                     /* the engine cancelled it: no answer */
    } else if (outcome == OCA_R_OK && kind != OCA_K_NONE && answer) {
        mcp_writer w;
        mcp_span a = { answer, n };
        head(&w, c, id);
        mcp_w_key(&w, kind == OCA_K_RESULT ? "result" : "error");
        mcp_w_raw(&w, a);
        mcp_w_obj_end(&w);
        send(c, &w);
        c->answered++;
        delivered = 1;
    } else if (effect == OCA_F_NONE) {
        snprintf(msg, sizeof msg, "AROS call not carried out (%s%s): nothing was sent to the native endpoint",
                 oca_outcome_name(outcome), s->local_cancelled ? ", cancelled on AROS" : "");
        error(c, id, -32001, msg, "none", oca_outcome_name(outcome));
        delivered = 1;
    } else if (effect == OCA_F_DONE) {
        snprintf(msg, sizeof msg, "AROS call carried out (%s) but its answer could not be handed over; it was not retried",
                 oca_outcome_name(outcome));
        error(c, id, -32004, msg, "done", oca_outcome_name(outcome));
        delivered = 1;
    } else {
        snprintf(msg, sizeof msg, "AROS call interrupted (%s%s): its effect is unknown (it may or may not have "
                 "happened) and it was not retried", oca_outcome_name(outcome), s->local_cancelled ? ", cancelled on AROS" : "");
        error(c, id, -32002, msg, "unknown", oca_outcome_name(outcome));
        delivered = 1;
    }
    memset(&e, 0, sizeof e);
    e.kind = OCA_EV_END;
    e.slot = slot;
    e.gen = s->gen;
    e.outcome = outcome;
    e.effect = effect;
    e.delivered = delivered;
    e.tool = s->tool;
    e.id = s->id;
    e.session = s->session;
    e.ms = c->ops.ms ? c->ops.ms(c->ops.ctx) - s->started : 0;
    e.text = s->gen != c->gen || !c->open ? "undeliverable: its connection ended" : s->engine_cancelled ? "cancelled by the engine" : NULL;
    if (c->ops.event) c->ops.event(c->ops.ctx, &e);
    s->state = OCA_FREE;
}

int oca_cancel_local(oca_core *c, int slot)
{
    if (slot < 0 || slot >= OCA_SLOTS || c->slot[slot].state != OCA_RUNNING || c->slot[slot].local_cancelled) return 0;
    c->slot[slot].local_cancelled = 1;
    c->ops.cancel(c->ops.ctx, slot);
    return 1;
}
