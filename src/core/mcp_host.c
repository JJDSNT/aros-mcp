#include "mcp_host.h"
#include <string.h>

/* A cursor in decimal; no C library formatting, so that this also builds into mcp.library. */
static void cursor_text(char more[16], int v)
{
    char d[12];
    int n = 0, i = 0;
    do d[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 11);
    while (n) more[i++] = d[--n];
    more[i] = 0;
}

static const mcp_tool *find(void *ctx, const mcp_doc *d, int name, void **hold)
{
    mcp_host *h = ctx;
    int i, k;
    for (i = 0; i < h->count; i++) {
        mcp_session *s = h->sessions[i];
        if (!mcp_prov_ref(s)) continue;
        for (k = 0; k < s->ntools; k++)
            if (mcp_json_str_eq(d, name, s->tools[k].name, strlen(s->tools[k].name))) {
                *hold = s;
                return &s->tools[k];
            }
        mcp_prov_unref(s);
    }
    return NULL;
}

/* A page ends where the next tool does not fit. The cursor is a place, session * 256 +
 * tool: what comes or goes between two pages may be missed or seen twice, as the protocol
 * allows. A hidden tool takes no room. */
#define TAIL 160                        /* what follows the array */
static int list(void *ctx, const mcp_doc *d, int cursor, mcp_writer *w, char more[16])
{
    mcp_host *h = ctx;
    int at = 0, i, k, wrote = 0;
    char s[8];
    if (cursor >= 0) {
        long n = mcp_json_str_copy(d, cursor, s, sizeof s);
        if (n < 1) return 0;
        for (i = 0; i < n; i++) {
            if (s[i] < '0' || s[i] > '9') return 0;
            at = at * 10 + (s[i] - '0');
        }
        if (at >> 8 >= h->count) return 0;
    }
    if (w->err) return 1;
    if (w->cap - w->len < TAIL) {       /* the server's own tools filled the page */
        cursor_text(more, at);
        return 1;
    }
    w->cap -= TAIL;
    k = at & 255;
    for (i = at >> 8; i < h->count && !more[0] && !w->err; i++, k = 0) {
        mcp_session *q = h->sessions[i];
        if (!mcp_prov_ref(q)) continue;
        for (; k < q->ntools && !w->err; k++) {
            mcp_writer before = *w;
            mcp_server_list_tool(w, &q->tools[k]);
            if (w->err && (wrote || cursor < 0)) {
                *w = before;
                cursor_text(more, i << 8 | k);
                break;
            }
            if (w->len != before.len) wrote = 1;
        }
        mcp_prov_unref(q);
    }
    w->cap += TAIL;
    return 1;
}

static void drop(void *ctx, void *hold)
{
    (void)ctx;
    mcp_prov_unref(hold);
}

static int defer(void *ctx, void *hold, const mcp_tool *t, mcp_span args, const mcp_token *tok)
{
    mcp_pcall *c = mcp_prov_reserve(hold);
    (void)ctx;
    if (!c) return 0;
    if (args.n > c->cap) {
        mcp_prov_unreserve(c);
        return 0;
    }
    memcpy(c->buf, args.p, args.n);
    c->len = args.n;
    c->tool = t;
    c->left_ms = tok->left_ms;
    return mcp_prov_post(c, tok->req);
}

static int complete(mcp_server *s, void *req, mcp_span id, int legacy, char *out, size_t cap, size_t *out_len)
{
    return mcp_host_complete(s, req, id, legacy, out, cap, out_len);
}

void mcp_host_init(mcp_host *h, mcp_server *server, mcp_session **sessions, int count, mcp_pool *pool)
{
    int i;
    for (i = 0; i < count; i++) {
        sessions[i]->pool = pool;
        sessions[i]->state = MCP_P_UNUSED;
        sessions[i]->charged = sessions[i]->unproven = 0;
    }
    h->page = 0;
    h->assign = NULL;
    h->assign_ctx = NULL;
    h->server = server;
    h->sessions = sessions;
    h->count = count;
    h->dir.find = find;
    h->dir.list = list;
    h->dir.drop = drop;
    h->dir.defer = defer;
    h->dir.complete = complete;
    h->dir.ctx = h;
    server->dir = &h->dir;
}

/* At most this many bytes in a list. */
static size_t listed(const mcp_tool *t)
{
    size_t n = strlen(t->name) + strlen(t->description) + (t->title ? strlen(t->title) : 0);
    return n * 6 + strlen(t->input_schema) + 128;
}

const char *mcp_host_open(mcp_host *h, mcp_session *s, const void *evidence)
{
    int i, j, k;
    if (!mcp_prov_idle(s)) return "the former session still holds the block";
    if (!s->ledger || !s->ledger->count || !s->block) return "no account";
    s->account = h->assign ? h->assign(h->assign_ctx, s, evidence) : 0;
    if (s->account < 0 || s->account >= s->ledger->count) s->account = 0;
    if (s->ntools < 1 || s->ntools > 255 || s->ncalls < 1 || s->max_quarantine < 1 || s->max_failures < 1)
        return "bad session limits";
    for (k = 0; k < s->ntools; k++) {
        const char *why = mcp_tool_check(&s->tools[k]);
        if (why) return why;
        if (s->tools[k].fn) return "a session tool has no callback";
        if (h->page && listed(&s->tools[k]) > h->page) return "a tool does not fit a page of the list";
        for (j = 0; j < k; j++)
            if (!strcmp(s->tools[j].name, s->tools[k].name)) return "duplicate tool name";
        for (j = 0; j < h->server->tool_count; j++)
            if (!strcmp(h->server->tools[j]->name, s->tools[k].name)) return "tool name is taken";
        for (i = 0; i < h->count; i++)
            if (h->sessions[i] != s && mcp_prov_ref(h->sessions[i])) {
                int taken = 0;
                for (j = 0; j < h->sessions[i]->ntools; j++)
                    taken |= !strcmp(h->sessions[i]->tools[j].name, s->tools[k].name);
                mcp_prov_unref(h->sessions[i]);
                if (taken) return "tool name is taken";
            }
    }
    return mcp_prov_open(s, s->pool);
}

int mcp_host_done(mcp_host *h)
{
    int i;
    for (i = 0; i < h->count; i++)
        if (h->sessions[i]->state != MCP_P_UNUSED && (!mcp_prov_idle(h->sessions[i]) || mcp_prov_pinned(h->sessions[i]))) return 0;
    h->server->dir = NULL;
    return 1;
}

int mcp_host_complete(mcp_server *s, mcp_req *r, mcp_span id, int legacy, char *out, size_t cap, size_t *out_len)
{
    mcp_pcall *c = r->call;
    mcp_span a;
    int st;
    a.p = c->buf;
    a.n = c->len <= c->cap ? c->len : 0;
    st = mcp_server_complete(s, id, legacy, a, c->is_error, out, cap, out_len);
    mcp_prov_consumed(c, r);
    return st;
}

int mcp_host_changed(mcp_host *h)
{
    int i, any = 0;
    for (i = 0; i < h->count; i++)
        if (h->sessions[i]->state != MCP_P_UNUSED) any |= mcp_prov_changed(h->sessions[i]);
    return any;
}
