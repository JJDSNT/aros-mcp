#include "mcp_client.h"
#include <string.h>

/* ---- requests ---- */

typedef struct { char *p; size_t cap, len; int bad; } sbuf;

static void sput(sbuf *b, const char *s, size_t n)
{
    if (b->bad || n > b->cap - b->len) { b->bad = 1; return; }
    memcpy(b->p + b->len, s, n);
    b->len += n;
}

static void sstr(sbuf *b, const char *s) { sput(b, s, strlen(s)); }

static void snum(sbuf *b, size_t v)
{
    char t[24];
    int i = 24;
    do { t[--i] = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
    sput(b, t + i, (size_t)(24 - i));
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int tchar(unsigned char c)
{
    return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') ||
           (c && strchr("!#$%&'*+-.^_`|~", c) != NULL);
}

/* A mirrored value, with the Base64 sentinel where plain text is not safe. */
static void svalue(sbuf *b, const char *s, size_t n)
{
    static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i;
    int plain = n > 0 && s[0] != ' ' && s[0] != '\t' && s[n - 1] != ' ' && s[n - 1] != '\t';
    for (i = 0; i < n && plain; i++)
        plain = (s[i] >= 0x20 && s[i] <= 0x7E) || s[i] == '\t';
    if (plain && n >= 11 && !memcmp(s, "=?base64?", 9) && !memcmp(s + n - 2, "?=", 2)) plain = 0;
    if (plain) { sput(b, s, n); return; }
    sstr(b, "=?base64?");
    for (i = 0; i < n; i += 3) {
        unsigned a = (unsigned char)s[i], c = i + 1 < n ? (unsigned char)s[i + 1] : 0u,
                 d = i + 2 < n ? (unsigned char)s[i + 2] : 0u;
        char q[4];
        q[0] = tab[a >> 2];
        q[1] = tab[(a & 3) << 4 | c >> 4];
        q[2] = i + 1 < n ? tab[(c & 15) << 2 | d >> 6] : '=';
        q[3] = i + 2 < n ? tab[d & 63] : '=';
        sput(b, q, 4);
    }
    sstr(b, "?=");
}

static int is_type(const mcp_doc *d, int n, int t) { return n >= 0 && d->nodes[n].type == t; }

static int primitive(const mcp_doc *d, int prop)
{
    int t = mcp_json_get(d, prop, "type");
    return mcp_json_str_eq(d, t, "string", 6) || mcp_json_str_eq(d, t, "integer", 7) ||
           mcp_json_str_eq(d, t, "boolean", 7);
}

#define SAFE_INT 9007199254740991LL

/* Walks properties chains; arg is the matching argument object or -1. */
static void mirror(sbuf *b, const mcp_doc *s, int schema, const mcp_doc *a, int arg)
{
    int props = mcp_json_get(s, schema, "properties"), k;
    if (!is_type(s, props, MCP_J_OBJ) || !is_type(a, arg, MCP_J_OBJ)) return;
    for (k = props + 1; k < s->nodes[props].end; k = s->nodes[k + 1].end) {
        int prop = k + 1, h = mcp_json_get(s, prop, "x-mcp-header"), v = -1, c;
        char buf[512];
        long n;
        int64_t num;
        for (c = arg + 1; c < a->nodes[arg].end; c = a->nodes[c + 1].end)
            if (mcp_json_str_eq_node(s, k, a, c)) v = c + 1;
        if (v < 0 || is_type(a, v, MCP_J_NULL)) continue;
        if (h < 0) { mirror(b, s, prop, a, v); continue; }
        n = mcp_json_str_copy(s, h, buf, sizeof buf);
        if (n <= 0) { b->bad = 1; return; }
        sstr(b, "Mcp-Param-");
        sput(b, buf, (size_t)n);
        sstr(b, ": ");
        if (is_type(a, v, MCP_J_STR)) {
            n = mcp_json_str_copy(a, v, buf, sizeof buf);
            if (n < 0) { b->bad = 1; return; }
            svalue(b, buf, (size_t)n);
        } else if (is_type(a, v, MCP_J_TRUE)) sstr(b, "true");
        else if (is_type(a, v, MCP_J_FALSE)) sstr(b, "false");
        else if (is_type(a, v, MCP_J_NUM) && mcp_json_int(a, v, &num) == MCP_INT_OK &&
                 num >= -SAFE_INT && num <= SAFE_INT) {
            if (num < 0) sstr(b, "-");
            snum(b, (size_t)(num < 0 ? -num : num));
        } else b->bad = 1;
        sstr(b, "\r\n");
    }
}

size_t mcp_client_message(const mcp_peer *peer, int id, const char *method, const char *tool,
                          mcp_span args, mcp_span cursor, char *out, size_t cap, int kind)
{
    mcp_writer w;
    mcp_w_init(&w, out, cap);
    mcp_w_obj(&w);
    mcp_w_key(&w, "jsonrpc");
    mcp_w_cstr(&w, "2.0");
    if (kind != MCP_MSG_NOTIFICATION) {
        mcp_w_key(&w, "id");
        mcp_w_int(&w, id);
    }
    mcp_w_key(&w, "method");
    mcp_w_cstr(&w, method);
    if (kind == MCP_MSG_NOTIFICATION) goto body_done;
    mcp_w_key(&w, "params");
    mcp_w_obj(&w);
    if (kind == MCP_MSG_INITIALIZE) {
        mcp_w_key(&w, "protocolVersion");
        mcp_w_cstr(&w, MCP_LEGACY_VERSION);
        mcp_w_key(&w, "capabilities");
        mcp_w_obj(&w);
        mcp_w_obj_end(&w);
        mcp_w_key(&w, "clientInfo");
        mcp_w_obj(&w);
        mcp_w_key(&w, "name");
        mcp_w_cstr(&w, peer->name);
        mcp_w_key(&w, "version");
        mcp_w_cstr(&w, peer->version);
        mcp_w_obj_end(&w);
        goto params_done;
    }
    if (peer->legacy) goto meta_done;
    mcp_w_key(&w, "_meta");
    mcp_w_obj(&w);
    mcp_w_key(&w, "io.modelcontextprotocol/protocolVersion");
    mcp_w_cstr(&w, MCP_PROTOCOL_VERSION);
    mcp_w_key(&w, "io.modelcontextprotocol/clientInfo");
    mcp_w_obj(&w);
    mcp_w_key(&w, "name");
    mcp_w_cstr(&w, peer->name);
    mcp_w_key(&w, "version");
    mcp_w_cstr(&w, peer->version);
    mcp_w_obj_end(&w);
    mcp_w_key(&w, "io.modelcontextprotocol/clientCapabilities");
    mcp_w_obj(&w);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
meta_done:
    if (tool) {
        mcp_w_key(&w, "name");
        mcp_w_cstr(&w, tool);
        if (args.p) {
            mcp_w_key(&w, "arguments");
            mcp_w_raw(&w, args);
        }
    }
    if (cursor.p) {
        mcp_w_key(&w, "cursor");
        mcp_w_raw(&w, cursor);
    }
params_done:
    mcp_w_obj_end(&w);
body_done:
    mcp_w_obj_end(&w);
    return w.err ? 0 : w.len;
}

static size_t build(const mcp_peer *peer, int id, const char *method, const char *tool, const char *args,
                    const mcp_doc *schema, int schema_node, mcp_span cursor, char *out, size_t cap, int kind)
{
    mcp_node an[128];
    mcp_doc ad;
    mcp_span raw = { args, args ? strlen(args) : 0 };
    sbuf b;
    size_t len;

    if (args && (mcp_json_parse(args, raw.n, an, 128, &ad) != MCP_JSON_OK || an[0].type != MCP_J_OBJ))
        return 0;
    len = mcp_client_message(peer, id, method, tool, raw, cursor, out, cap, kind);
    if (!len) return 0;
    /* Build the HTTP envelope in the same output buffer. */
    memmove(out + cap - len, out, len);
    b.p = out;
    b.cap = cap - len;
    b.len = 0;
    b.bad = 0;
    sstr(&b, "POST ");
    sstr(&b, peer->path);
    sstr(&b, " HTTP/1.1\r\nHost: ");
    sstr(&b, peer->host);
    sstr(&b, "\r\nConnection: close\r\nContent-Type: application/json\r\n"
             "Accept: application/json, text/event-stream\r\n");
    if (peer->bearer) {
        sstr(&b, "Authorization: Bearer ");
        sstr(&b, peer->bearer);
        sstr(&b, "\r\n");
    }
    if (kind == MCP_MSG_INITIALIZE) ;                   /* the version is in the body; no session yet */
    else if (peer->legacy) {
        sstr(&b, "MCP-Protocol-Version: ");
        sstr(&b, peer->lversion ? peer->lversion : MCP_LEGACY_VERSION);
        sstr(&b, "\r\n");
        if (peer->session) {
            sstr(&b, "MCP-Session-Id: ");
            sstr(&b, peer->session);
            sstr(&b, "\r\n");
        }
    } else {
        sstr(&b, "MCP-Protocol-Version: " MCP_PROTOCOL_VERSION "\r\nMcp-Method: ");
        sstr(&b, method);
        sstr(&b, "\r\n");
    }
    if (tool && !peer->legacy) {
        sstr(&b, "Mcp-Name: ");
        svalue(&b, tool, strlen(tool));
        sstr(&b, "\r\n");
        if (schema && args) mirror(&b, schema, schema_node, &ad, 0);
    }
    sstr(&b, "Content-Length: ");
    snum(&b, len);
    sstr(&b, "\r\n\r\n");
    if (b.bad) return 0;
    memmove(out + b.len, out + cap - len, len);
    return b.len + len;
}

size_t mcp_client_request(const mcp_peer *peer, int id, const char *method, const char *tool,
                          const char *args, const mcp_doc *schema, int schema_node, char *out, size_t cap)
{
    mcp_span none = { NULL, 0 };
    return build(peer, id, method, tool, args, schema, schema_node, none, out, cap, MCP_MSG_REQUEST);
}

size_t mcp_client_initialize(const mcp_peer *peer, int id, char *out, size_t cap)
{
    mcp_span none = { NULL, 0 };
    return build(peer, id, "initialize", NULL, NULL, NULL, -1, none, out, cap, MCP_MSG_INITIALIZE);
}

size_t mcp_client_initialized(const mcp_peer *peer, char *out, size_t cap)
{
    mcp_span none = { NULL, 0 };
    return build(peer, 0, "notifications/initialized", NULL, NULL, NULL, -1, none, out, cap, MCP_MSG_NOTIFICATION);
}

static int cursor_ok(const char *p, size_t n)
{
    size_t i;
    if (!n || n > MCP_SSE_ID_MAX) return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)p[i] < 0x21 || (unsigned char)p[i] > 0x7e) return 0;
    return 1;
}

size_t mcp_client_resume(const mcp_peer *peer, const char *cursor, char *out, size_t cap)
{
    sbuf b = { out, cap, 0, 0 };
    if (!peer->legacy || !cursor_ok(cursor, strlen(cursor))) return 0;
    sstr(&b, "GET ");
    sstr(&b, peer->path);
    sstr(&b, " HTTP/1.1\r\nHost: ");
    sstr(&b, peer->host);
    sstr(&b, "\r\nConnection: close\r\nAccept: text/event-stream\r\nMCP-Protocol-Version: ");
    sstr(&b, peer->lversion ? peer->lversion : MCP_LEGACY_VERSION);
    if (peer->session) {
        sstr(&b, "\r\nMCP-Session-Id: ");
        sstr(&b, peer->session);
    }
    if (peer->bearer) {
        sstr(&b, "\r\nAuthorization: Bearer ");
        sstr(&b, peer->bearer);
    }
    sstr(&b, "\r\nLast-Event-ID: ");
    sstr(&b, cursor);
    sstr(&b, "\r\n\r\n");
    return b.bad ? 0 : b.len;
}

long mcp_client_code(const mcp_doc *d, int error)
{
    int64_t v;
    int c = mcp_json_get(d, error, "code");
    return c >= 0 && d->nodes[c].type == MCP_J_NUM && mcp_json_int(d, c, &v) == MCP_INT_OK &&
           v >= -2147483647 && v <= 2147483647 ? (long)v : 0;
}

static int names(const mcp_doc *d, int arr, const char *v)
{
    int i;
    if (arr < 0 || d->nodes[arr].type != MCP_J_ARR) return 0;
    for (i = arr + 1; i < d->nodes[arr].end; i = d->nodes[i].end)
        if (mcp_json_str_eq(d, i, v, strlen(v))) return 1;
    return 0;
}

int mcp_client_probe(int status, int kind, const mcp_doc *d, int node)
{
    long code;
    /* A result is modern only when it is a DiscoverResult naming our version (supportedVersions is
     * required there). Another result (a lenient 2025-11-25 server answering any method) goes to
     * the legacy handshake, which validates itself (ISSUE-0004, the official tool's legacy mock). */
    if (kind == MCP_C_RESULT)
        return names(d, mcp_json_get(d, node, "supportedVersions"), MCP_PROTOCOL_VERSION) ? MCP_ERA_MODERN : MCP_ERA_LEGACY;
    if (kind == MCP_C_ERROR) {
        code = mcp_client_code(d, node);
        if (code == MCP_E_VERSION) {
            int sup = mcp_json_get(d, mcp_json_get(d, node, "data"), "supported");
            if (names(d, sup, MCP_PROTOCOL_VERSION)) return -1;    /* refused what it names */
            return names(d, sup, MCP_LEGACY_VERSION) ? MCP_ERA_LEGACY : -1;
        }
        if (code == -32020 || code == -32021) return -1;
        return MCP_ERA_LEGACY;
    }
    return status >= 400 && status < 500 ? MCP_ERA_LEGACY : -1;
}

size_t mcp_client_list(const mcp_peer *peer, int id, const mcp_doc *last, int result, char *out, size_t cap)
{
    mcp_span cursor = { NULL, 0 };
    if (last) {
        int n = mcp_json_get(last, result, "nextCursor");
        if (n < 0 || last->nodes[n].type != MCP_J_STR) return 0;
        cursor = mcp_json_raw(last, n);
    }
    return build(peer, id, "tools/list", NULL, NULL, NULL, -1, cursor, out, cap, MCP_MSG_REQUEST);
}

/* ---- x-mcp-header rules for tools/list ---- */

/* Counts annotations anywhere below n. A "properties" object's keys are names,
 * not keywords, but counting a property called x-mcp-header only makes us
 * stricter. */
static int count_all(const mcp_doc *d, int n)
{
    int i, c = 0;
    for (i = n; i < d->nodes[n].end; i++) {
        int k;
        if (d->nodes[i].type != MCP_J_OBJ) continue;
        for (k = i + 1; k < d->nodes[i].end; k = d->nodes[k + 1].end)
            if (mcp_json_str_eq(d, k, "x-mcp-header", 12)) c++;
    }
    return c;
}

static int ieq_nodes(const mcp_doc *d, int a, int b)
{
    char x[128], y[128];
    long n = mcp_json_str_copy(d, a, x, sizeof x), m = mcp_json_str_copy(d, b, y, sizeof y), i;
    if (n != m) return 0;
    for (i = 0; i < n; i++)
        if (lower((unsigned char)x[i]) != lower((unsigned char)y[i])) return 0;
    return 1;
}

#define MAX_MIRROR 16
typedef struct { int seen[MAX_MIRROR], n, bad; } mset;

static void reachable(const mcp_doc *d, int schema, mset *m)
{
    int props = mcp_json_get(d, schema, "properties"), k, i;
    if (!is_type(d, props, MCP_J_OBJ)) return;
    for (k = props + 1; k < d->nodes[props].end; k = d->nodes[k + 1].end) {
        int h = mcp_json_get(d, k + 1, "x-mcp-header");
        if (h >= 0) {
            char buf[128];
            long n = is_type(d, h, MCP_J_STR) ? mcp_json_str_copy(d, h, buf, sizeof buf) : -1, j;
            if (n <= 0 || !primitive(d, k + 1) || m->n >= MAX_MIRROR) { m->bad = 1; return; }
            for (j = 0; j < n; j++)
                if (!tchar((unsigned char)buf[j])) m->bad = 1;
            for (i = 0; i < m->n; i++)
                if (ieq_nodes(d, m->seen[i], h)) m->bad = 1;
            m->seen[m->n++] = h;
        }
        reachable(d, k + 1, m);
    }
}

int mcp_client_tool_ok(const mcp_doc *d, int tool)
{
    mset m;
    int s = mcp_json_get(d, tool, "inputSchema");
    if (!is_type(d, mcp_json_get(d, tool, "name"), MCP_J_STR) || !is_type(d, s, MCP_J_OBJ)) return 0;
    memset(&m, 0, sizeof m);
    reachable(d, s, &m);
    return !m.bad && m.n == count_all(d, s);
}

/* ---- responses ---- */

enum { S_HEAD, S_BODY, S_CHUNK_SIZE, S_CHUNK_EXT, S_CHUNK_DATA, S_CHUNK_END, S_TRAILER, S_DONE, S_BAD, S_LIMIT };
enum { F_LENGTH, F_CHUNKED, F_CLOSE };
#define RX_HEAD_MAX 4096
#define RX_TOTAL_MAX 0x400000u

void mcp_rx_init(mcp_rx *rx, int id, char *buf, size_t cap, mcp_node *nodes, int node_cap)
{
    memset(rx, 0, sizeof *rx);
    rx->id = id;
    rx->buf = buf;
    rx->cap = cap;
    rx->nodes = nodes;
    rx->node_cap = node_cap;
    rx->st = S_HEAD;
}

static int hname(const char *p, const char *e, const char *name, mcp_span *v)
{
    size_t i, n = strlen(name);
    if ((size_t)(e - p) <= n || p[n] != ':') return 0;
    for (i = 0; i < n; i++)
        if (lower((unsigned char)p[i]) != name[i]) return 0;
    p += n + 1;
    while (p < e && (*p == ' ' || *p == '\t')) p++;
    while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--;
    v->p = p;
    v->n = (size_t)(e - p);
    return 1;
}

static int vstart(mcp_span v, const char *s)
{
    size_t i, n = strlen(s);
    if (v.n < n || (v.n > n && v.p[n] != ';' && v.p[n] != ' ')) return 0;
    for (i = 0; i < n; i++)
        if (lower((unsigned char)v.p[i]) != s[i]) return 0;
    return 1;
}

/* The buffer holds a complete head, ending in a blank line. */
static void head_done(mcp_rx *rx)
{
    const char *p = rx->buf, *end = rx->buf + rx->len - 2, *e;
    mcp_span v;
    int have_len = 0, json = 0;
    size_t i;

    rx->st = S_BAD;
    if (rx->len < 17 || memcmp(p, "HTTP/1.", 7) || p[8] != ' ') return;
    rx->status = 0;
    for (i = 9; i < 12; i++) {
        if (p[i] < '0' || p[i] > '9') return;
        rx->status = rx->status * 10 + (p[i] - '0');
    }
    rx->framing = F_CLOSE;
    rx->left = 0;
    rx->sse = 0;
    for (p = memchr(p, '\n', rx->len), p++; p < end; p = e + 2) {
        for (e = p; e < end && *e != '\r'; e++) ;
        if (e >= end || e[1] != '\n') return;
        if (hname(p, e, "content-length", &v)) {
            if (have_len || !v.n) return;
            have_len = 1;
            for (i = 0; i < v.n; i++) {
                if (v.p[i] < '0' || v.p[i] > '9') return;
                if (rx->left <= RX_TOTAL_MAX) rx->left = rx->left * 10 + (size_t)(v.p[i] - '0');
            }
        } else if (hname(p, e, "transfer-encoding", &v)) {
            if (rx->framing == F_CHUNKED || !vstart(v, "chunked")) return;
            rx->framing = F_CHUNKED;
        } else if (hname(p, e, "content-type", &v)) {
            json = vstart(v, "application/json");
            rx->sse = vstart(v, "text/event-stream");
        } else if (hname(p, e, "content-encoding", &v) && !vstart(v, "identity")) return;
        else if (hname(p, e, "mcp-session-id", &v)) {
            rx->sid_n = v.n && v.n <= MCP_SID_MAX ? (int)v.n : -1;
            for (i = 0; i < v.n && rx->sid_n > 0; i++)
                if (v.p[i] < 0x21 || v.p[i] > 0x7E) rx->sid_n = -1;    /* visible ASCII only */
            if (rx->sid_n > 0) { memcpy(rx->sid, v.p, v.n); rx->sid[v.n] = 0; }
        }
    }
    rx->len = rx->line = 0;
    if (rx->status == 202) { rx->st = S_DONE; return; }    /* a notification taken: no body */
    if (rx->status < 200) { rx->st = rx->status == 101 ? S_BAD : S_HEAD; return; }
    if (rx->framing == F_CHUNKED && have_len) return;
    if (!json && !rx->sse) return;
    if (rx->framing == F_CHUNKED) { rx->st = S_CHUNK_SIZE; rx->left = 0; return; }
    if (have_len) {
        rx->framing = F_LENGTH;
        if (rx->left > RX_TOTAL_MAX) { rx->st = S_LIMIT; return; }
        if (rx->left == 0) return;
    }
    rx->st = S_BODY;
}

/* Is the message in buf the answer to our request? */
static int answer_id(const mcp_doc *d, int id)
{
    int64_t v;
    int n = mcp_json_get(d, 0, "id");
    return n >= 0 && d->nodes[n].type == MCP_J_NUM && mcp_json_int(d, n, &v) == MCP_INT_OK && v == id;
}

static int answer_envelope(const char *buf, size_t len, mcp_node *nodes, int cap, mcp_doc *d)
{
    return mcp_json_parse(buf, len, nodes, cap, d) == MCP_JSON_OK &&
           d->nodes[0].type == MCP_J_OBJ && mcp_json_get(d, 0, "method") < 0;
}

static void sse_resume_field(mcp_sse_resume *resume, const char *p, size_t n)
{
    if (n == 2 && !memcmp(p, "id", 2)) {
        resume->pending[0] = 0;
        resume->has_pending = 1;
    } else if (n >= 3 && !memcmp(p, "id:", 3)) {
        p += 3;
        n -= 3;
        if (n && *p == ' ') { p++; n--; }
        if (memchr(p, 0, n)) return;    /* SSE ignores id fields containing NUL */
        if (!cursor_ok(p, n)) n = 0;    /* never resume from a superseded cursor */
        memcpy(resume->pending, p, n);
        resume->pending[n] = 0;
        resume->has_pending = 1;
    } else if (n > 6 && n < 32 && !memcmp(p, "retry:", 6)) {
        unsigned long ms = 0;
        size_t i = p[6] == ' ' ? 7 : 6;
        if (i == n) return;
        for (; i < n; i++) {
            if (p[i] < '0' || p[i] > '9') return;
            if (ms < 0x7ffffffful)
                ms = ms > 214748363ul ? 0x7ffffffful : ms * 10 + (unsigned long)(p[i] - '0');
        }
        resume->retry_ms = ms;
    }
}

static void body_byte(mcp_rx *rx, char c)
{
    mcp_doc d;
    if (++rx->total > RX_TOTAL_MAX) { rx->st = S_LIMIT; return; }
    if (!rx->sse) {
        if (rx->len >= rx->cap) { rx->st = S_LIMIT; return; }
        rx->buf[rx->len++] = c;
        return;
    }
    /* Server-sent events: lines end in CR, LF or CRLF. The data of the event
     * being read lies in buf[0..line), the current line after it. */
    if (c == '\n' && rx->last_cr) { rx->last_cr = 0; return; }
    rx->last_cr = c == '\r';
    if (c != '\n' && c != '\r') {
        /* Comments and unknown fields are not kept beyond their name. */
        size_t n = rx->len - rx->line;
        const char *p = rx->buf + rx->line;
        if (n >= 5 && memcmp(p, "data:", 5)) {
            if (!rx->resume) return;
            if (!memcmp(p, "id:", 3)) {
                /* Keep one extra byte to detect an oversized value. */
                if (n >= MCP_SSE_ID_MAX + 5) return;
            } else if (memcmp(p, "retry", 5) || n >= 32) return;
        }
        if (rx->len >= rx->cap) { rx->st = S_LIMIT; return; }
        rx->buf[rx->len++] = c;
        return;
    }
    if (rx->len == rx->line) {              /* blank: dispatch */
        if (rx->resume && rx->resume->has_pending) {
            memcpy(rx->resume->cursor, rx->resume->pending, sizeof rx->resume->cursor);
            rx->resume->has_pending = 0;
        }
        rx->len = rx->line ? rx->line - 1 : 0;      /* last newline */
        if (rx->has_data && answer_envelope(rx->buf, rx->len, rx->nodes, rx->node_cap, &d) &&
            answer_id(&d, rx->id)) { rx->st = S_DONE; return; }
        rx->len = rx->line = 0;
        rx->has_data = 0;
        return;
    }
    if (rx->len - rx->line >= 5 && !memcmp(rx->buf + rx->line, "data:", 5)) {
        size_t skip = rx->len - rx->line > 5 && rx->buf[rx->line + 5] == ' ' ? 6 : 5;
        size_t n = rx->len - rx->line - skip;
        memmove(rx->buf + rx->line, rx->buf + rx->line + skip, n);
        rx->len = rx->line + n;
        rx->buf[rx->len++] = '\n';
        rx->line = rx->len;
        rx->has_data = 1;
    } else {
        if (rx->resume)
            sse_resume_field(rx->resume, rx->buf + rx->line, rx->len - rx->line);
        rx->len = rx->line;
    }
}

static void body_end(mcp_rx *rx)
{
    rx->stream_ended = rx->sse;
    rx->st = rx->sse ? S_BAD : S_DONE;
}

int mcp_rx_feed(mcp_rx *rx, const char *p, size_t n)
{
    size_t i;
    if (n == 0 && rx->st == S_BODY && rx->framing == F_CLOSE) body_end(rx);
    else if (n == 0 && rx->st < S_DONE) {
        rx->stream_ended = rx->sse && rx->st != S_HEAD;
        rx->st = S_BAD;
    }
    for (i = 0; i < n && rx->st < S_DONE; i++) {
        char c = p[i];
        switch (rx->st) {
        case S_HEAD:
            if (rx->len >= rx->cap || rx->len >= RX_HEAD_MAX) { rx->st = S_LIMIT; break; }
            rx->buf[rx->len++] = c;
            if (rx->len >= 4 && !memcmp(rx->buf + rx->len - 4, "\r\n\r\n", 4)) head_done(rx);
            break;
        case S_BODY:
            body_byte(rx, c);
            if (rx->st == S_BODY && rx->framing == F_LENGTH && --rx->left == 0)
                body_end(rx);
            break;
        case S_CHUNK_SIZE: {
            int h = c >= '0' && c <= '9' ? c - '0' : lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1;
            if (h >= 0) {
                if (rx->left > RX_TOTAL_MAX) { rx->st = S_LIMIT; break; }
                rx->left = rx->left * 16 + (size_t)h;
                rx->last_cr |= 2;           /* a digit was seen */
                break;
            }
            if (!(rx->last_cr & 2) || (c != '\r' && c != ';' && c != ' ' && c != '\t')) { rx->st = S_BAD; break; }
            rx->last_cr &= 1;
            rx->st = S_CHUNK_EXT;
            break;
        }
        case S_CHUNK_EXT:
            if (c == '\n') rx->st = rx->left ? S_CHUNK_DATA : S_TRAILER;
            else if (++rx->total > RX_TOTAL_MAX) rx->st = S_LIMIT;
            if (rx->st == S_TRAILER) rx->left = 0;
            break;
        case S_CHUNK_DATA:
            body_byte(rx, c);
            if (rx->st == S_CHUNK_DATA && --rx->left == 0) rx->st = S_CHUNK_END;
            break;
        case S_CHUNK_END:
            if (c == '\r') break;
            rx->st = c == '\n' ? S_CHUNK_SIZE : S_BAD;
            break;
        case S_TRAILER:
            /* left counts the bytes of the current trailer line */
            if (++rx->total > RX_TOTAL_MAX) { rx->st = S_LIMIT; break; }
            if (c == '\r') break;
            if (c != '\n') { rx->left++; break; }
            if (rx->left) { rx->left = 0; break; }
            body_end(rx);
            break;
        }
    }
    return rx->st == S_DONE ? MCP_RX_DONE : rx->st == S_BAD ? MCP_RX_BAD :
           rx->st == S_LIMIT ? MCP_RX_LIMIT : MCP_RX_MORE;
}

static int decode_answer(const mcp_doc *d, int id, int allow_unidentified, int *node)
{
    int64_t code;
    int e, r, t, mine;
    if (!mcp_json_str_eq(d, mcp_json_get(d, 0, "jsonrpc"), "2.0", 3))
        return MCP_C_INVALID;
    mine = answer_id(d, id);
    e = mcp_json_get(d, 0, "error");
    r = mcp_json_get(d, 0, "result");
    if ((e >= 0) == (r >= 0)) return MCP_C_INVALID;
    if (e >= 0) {
        /* An error may lack the id when the server could not read it. */
        if (!mine && (!allow_unidentified || mcp_json_get(d, 0, "id") >= 0)) return MCP_C_INVALID;
        t = mcp_json_get(d, e, "code");
        if (!is_type(d, t, MCP_J_NUM) || mcp_json_int(d, t, &code) != MCP_INT_OK ||
            !is_type(d, mcp_json_get(d, e, "message"), MCP_J_STR))
            return MCP_C_INVALID;
        *node = e;
        return MCP_C_ERROR;
    }
    if (!mine || !is_type(d, r, MCP_J_OBJ)) return MCP_C_INVALID;
    t = mcp_json_get(d, r, "resultType");
    /* We declare no capability that could make input_required legitimate. */
    if (t >= 0 && !mcp_json_str_eq(d, t, "complete", 8)) return MCP_C_INVALID;
    *node = r;
    return MCP_C_RESULT;
}


int mcp_client_message_answer(const char *buf, size_t len, int id, mcp_node *nodes, int cap,
                              mcp_doc *d, int *node)
{
    if (!answer_envelope(buf, len, nodes, cap, d)) return MCP_C_INVALID;
    return decode_answer(d, id, 0, node);
}

int mcp_rx_answer(mcp_rx *rx, mcp_doc *d, int *node)
{
    int kind, result;
    if (rx->st != S_DONE || !answer_envelope(rx->buf, rx->len, rx->nodes, rx->node_cap, d))
        return MCP_C_INVALID;
    kind = decode_answer(d, rx->id, 1, &result);
    if (kind == MCP_C_RESULT && rx->status != 200) return MCP_C_INVALID;
    if (kind != MCP_C_INVALID) *node = result;
    return kind;
}
