#include "mcp_server.h"
#include "mcp_schema.h"
#include <string.h>

#define META_VERSION "io.modelcontextprotocol/protocolVersion"
#define META_CAPS    "io.modelcontextprotocol/clientCapabilities"
#define META_CLIENT  "io.modelcontextprotocol/clientInfo"
#define META_SERVER  "io.modelcontextprotocol/serverInfo"

const char *mcp_tool_check(mcp_tool *t)
{
    size_t i, n = t->name ? strlen(t->name) : 0;
    if (n < 1 || n > 128) return "tool name length";
    for (i = 0; i < n; i++) {
        char c = t->name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.'))
            return "tool name character";
    }
    if (!t->description || !*t->description) return "tool needs a description";
    if (!t->input_schema) return "tool needs a schema";
    if (mcp_json_parse(t->input_schema, strlen(t->input_schema),
                       t->schema_nodes, t->schema_cap, &t->schema) != MCP_JSON_OK)
        return "schema is not valid JSON within limits";
    return mcp_schema_check(&t->schema);
}

const char *mcp_server_add_tool(mcp_server *s, mcp_tool *t)
{
    const char *why = mcp_tool_check(t);
    int j;
    if (why) return why;
    if (!t->fn) return "tool needs a handler";
    if (s->tool_count >= s->tool_cap) return "tool table full";
    for (j = 0; j < s->tool_count; j++)
        if (!strcmp(s->tools[j]->name, t->name)) return "duplicate tool name";
    s->tools[s->tool_count++] = t;
    return NULL;
}

/* One request being answered. */
typedef struct {
    mcp_server *s;
    const mcp_token *tok;
    mcp_doc d;
    mcp_span id;                /* raw lexeme, n == 0 when unknown */
    char *out;
    size_t cap, *out_len;
    int legacy;                 /* the era of this request (ISSUE-0021) */
} call;

static void versions(call *c, mcp_writer *w);

static mcp_span cs(const char *s)
{
    mcp_span r;
    r.p = s;
    r.n = strlen(s);
    return r;
}

static void envelope(call *c, mcp_writer *w)
{
    mcp_w_init(w, c->out, c->cap);
    mcp_w_obj(w);
    mcp_w_key(w, "jsonrpc");
    mcp_w_cstr(w, "2.0");
    if (c->id.n) {
        mcp_w_key(w, "id");
        mcp_w_raw(w, c->id);
    }
}

static int finish(call *c, mcp_writer *w, int status)
{
    if (w->err || w->depth) {
        *c->out_len = 0;
        return 500;
    }
    *c->out_len = w->len;
    return status;
}

/* requested.p adds the UnsupportedProtocolVersion data: the versions served, and requested,
 * a JSON string lexeme (raw) or plain bytes. A legacy request's errors go with HTTP 200: the
 * 2025-11-25 transport gives JSON-RPC errors no status of their own. */
static int fail_s(call *c, int status, int code, const char *msg, mcp_span requested, int raw)
{
    mcp_writer w;
    if (c->legacy) status = 200;
    envelope(c, &w);
    mcp_w_key(&w, "error");
    mcp_w_obj(&w);
    mcp_w_key(&w, "code");
    mcp_w_int(&w, code);
    mcp_w_key(&w, "message");
    mcp_w_cstr(&w, msg);
    if (requested.p) {
        mcp_w_key(&w, "data");
        mcp_w_obj(&w);
        mcp_w_key(&w, "supported");
        versions(c, &w);
        mcp_w_key(&w, "requested");
        if (raw) mcp_w_raw(&w, requested);
        else mcp_w_str(&w, requested.p, requested.n);
        mcp_w_obj_end(&w);
    }
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    return finish(c, &w, status);
}

static int fail_v(call *c, int status, int code, const char *msg, int requested)
{
    mcp_span r;
    r.p = NULL;
    r.n = 0;
    if (requested >= 0) r = mcp_json_raw(&c->d, requested);
    return fail_s(c, status, code, msg, r, 1);
}

static int fail(call *c, int status, int code, const char *msg)
{
    return fail_v(c, status, code, msg, -1);
}

/* The versions this server serves, modern first. */
static void versions(call *c, mcp_writer *w)
{
    mcp_w_arr(w);
    mcp_w_cstr(w, MCP_PROTOCOL_VERSION);
    if (c->s && !c->s->no_legacy) mcp_w_cstr(w, MCP_LEGACY_VERSION);
    mcp_w_arr_end(w);
}

static int is(const call *c, int node, int type)
{
    return node >= 0 && c->d.nodes[node].type == type;
}

/* A legacy result has none of the modern fields: no resultType, no serverInfo in _meta, no cache
 * hints (serverInfo went once, in the initialize answer). */
static void result_begin(call *c, mcp_writer *w)
{
    envelope(c, w);
    mcp_w_key(w, "result");
    mcp_w_obj(w);
    if (c->legacy) return;
    mcp_w_key(w, "resultType");
    mcp_w_cstr(w, "complete");
    mcp_w_key(w, "_meta");
    mcp_w_obj(w);
    mcp_w_key(w, META_SERVER);
    mcp_w_obj(w);
    mcp_w_key(w, "name");
    mcp_w_cstr(w, c->s->name);
    mcp_w_key(w, "version");
    mcp_w_cstr(w, c->s->version);
    mcp_w_obj_end(w);
    mcp_w_obj_end(w);
}

static int result_end(call *c, mcp_writer *w)
{
    mcp_w_obj_end(w);
    mcp_w_obj_end(w);
    if (w->err) return fail(c, 500, MCP_E_INTERNAL, "Response exceeds the configured limit");
    return finish(c, w, 200);
}

/* Conservative: never shared between callers, always revalidated. */
static void cache_hints(call *c, mcp_writer *w)
{
    if (c->legacy) return;
    mcp_w_key(w, "ttlMs");
    mcp_w_int(w, 0);
    mcp_w_key(w, "cacheScope");
    mcp_w_cstr(w, "private");
}

static int do_discover(call *c)
{
    mcp_writer w;
    result_begin(c, &w);
    mcp_w_key(&w, "supportedVersions");
    versions(c, &w);
    mcp_w_key(&w, "capabilities");
    mcp_w_obj(&w);
    mcp_w_key(&w, "tools");
    mcp_w_obj(&w);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    if (c->s->instructions) {
        mcp_w_key(&w, "instructions");
        mcp_w_cstr(&w, c->s->instructions);
    }
    cache_hints(c, &w);
    return result_end(c, &w);
}

void mcp_server_list_tool(mcp_writer *w, const mcp_tool *t)
{
    if (!t->exposed) return;
    mcp_w_obj(w);
    mcp_w_key(w, "name");
    mcp_w_cstr(w, t->name);
    if (t->title) {
        mcp_w_key(w, "title");
        mcp_w_cstr(w, t->title);
    }
    mcp_w_key(w, "description");
    mcp_w_cstr(w, t->description);
    mcp_w_key(w, "inputSchema");
    mcp_w_raw(w, cs(t->input_schema));
    mcp_w_key(w, "annotations");
    mcp_w_obj(w);
    mcp_w_key(w, "readOnlyHint");
    mcp_w_bool(w, t->read_only);
    if (!t->read_only) {                        /* said either way: the default would be "destructive" */
        mcp_w_key(w, "destructiveHint");
        mcp_w_bool(w, t->destructive);
    }
    mcp_w_obj_end(w);
    mcp_w_obj_end(w);
}

static int do_list(call *c, int params)
{
    mcp_writer w;
    const mcp_dir *dir = c->s->dir;
    char more[16];
    int i, cursor = mcp_json_get(&c->d, params, "cursor");
    more[0] = 0;
    result_begin(c, &w);
    mcp_w_key(&w, "tools");
    mcp_w_arr(&w);
    /* A server's own tools always fit the first page, so only a directory issues cursors. */
    for (i = 0; cursor < 0 && i < c->s->tool_count; i++) mcp_server_list_tool(&w, c->s->tools[i]);
    if (dir ? !dir->list(dir->ctx, &c->d, cursor, &w, more) : cursor >= 0)
        return fail(c, 200, MCP_E_PARAMS, "Invalid cursor");
    mcp_w_arr_end(&w);
    if (more[0]) {
        mcp_w_key(&w, "nextCursor");
        mcp_w_cstr(&w, more);
    }
    cache_hints(c, &w);
    return result_end(c, &w);
}

static void text_content(mcp_writer *w, const char *s, size_t n)
{
    mcp_w_key(w, "content");
    mcp_w_arr(w);
    mcp_w_obj(w);
    mcp_w_key(w, "type");
    mcp_w_cstr(w, "text");
    mcp_w_key(w, "text");
    mcp_w_str(w, s, n);
    mcp_w_obj_end(w);
    mcp_w_arr_end(w);
}

static int tool_error(call *c, const char *msg, size_t n)
{
    mcp_writer w;
    result_begin(c, &w);
    text_content(&w, msg, n);
    mcp_w_key(&w, "isError");
    mcp_w_bool(&w, 1);
    return result_end(c, &w);
}

static void append(char *b, size_t cap, size_t *n, const char *s)
{
    size_t k = strlen(s);
    if (k > cap - *n) k = cap - *n;
    memcpy(b + *n, s, k);
    *n += k;
}

/* ---- mirrored header comparison ---- */

static int b64(unsigned char ch)
{
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

/* Does the header carry exactly this string node? Decodes the sentinel form
 * strictly (canonical padding and zero spare bits). */
static int header_eq(const call *c, mcp_span h, int node)
{
    char buf[MCP_MAX_ID];
    size_t i, n = 0;

    if (!h.p) return 0;
    for (i = 0; i < h.n; i++)
        if ((unsigned char)h.p[i] < 0x20 ? h.p[i] != '\t' : (unsigned char)h.p[i] > 0x7E) return 0;
    if (h.n < 11 || memcmp(h.p, "=?base64?", 9) || memcmp(h.p + h.n - 2, "?=", 2))
        return mcp_json_str_eq(&c->d, node, h.p, h.n);

    h.p += 9;
    h.n -= 11;
    if (h.n % 4 || h.n / 4 * 3 > sizeof buf) return 0;
    for (i = 0; i < h.n; i += 4) {
        int q[4], k, pad = 0;
        for (k = 0; k < 4; k++) {
            char ch = h.p[i + (size_t)k];
            if (ch == '=' && i + 4 == h.n && k >= 2) { pad++; q[k] = 0; continue; }
            q[k] = b64((unsigned char)ch);
            if (q[k] < 0 || pad) return 0;
        }
        if ((pad == 2 && (q[1] & 15)) || (pad == 1 && (q[2] & 3))) return 0;
        buf[n++] = (char)(q[0] << 2 | q[1] >> 4);
        if (pad < 2) buf[n++] = (char)((q[1] & 15) << 4 | q[2] >> 2);
        if (pad < 1) buf[n++] = (char)((q[2] & 3) << 6 | q[3]);
    }
    return mcp_json_str_eq(&c->d, node, buf, n);
}

/* Runs fn and turns the one value it writes into the result. */
static int emit(call *c, mcp_tool_fn fn, void *user, const mcp_doc *ad, int args)
{
    mcp_writer w, plain, inner;
    const char *why;
    size_t start;

    result_begin(c, &w);
    plain = w;
    mcp_w_key(&w, "structuredContent");
    start = w.len;
    /* The handler gets its own root, so it cannot touch the envelope. */
    mcp_w_init(&inner, w.buf + w.len, w.err ? 0 : w.cap - w.len);
    why = NULL;
    if (fn(user, c->tok, ad, args, &inner, &why) != 0) {
        if (!why) why = "Tool failed";
        return tool_error(c, why, strlen(why));
    }
    if (w.err || inner.err == MCP_W_FULL)
        return tool_error(c, "Tool output exceeds the configured limit", 40);
    if (inner.err || inner.depth || !inner.done)
        return fail(c, 500, MCP_E_INTERNAL, "Tool produced invalid output");
    /* Built value by value it is valid by construction; pasted text is not. The
     * request's nodes are free by now: only its id is still needed. */
    if (inner.raw) {
        int p = mcp_json_parse(w.buf + start, inner.len, c->s->nodes, c->s->node_cap, &c->d);
        if (p == MCP_JSON_LIMIT) return tool_error(c, "Tool output exceeds the configured limit", 40);
        if (p != MCP_JSON_OK) return fail(c, 500, MCP_E_INTERNAL, "Tool produced invalid output");
    }
    if (w.buf[start] == '"') {
        /* Plain text: slide the encoded string to its place under content. */
        static const char pre[] = ",\"content\":[{\"type\":\"text\",\"text\":";
        /* without the comma when it is the result's first field (a legacy result) */
        size_t skip = plain.buf[plain.len - 1] == '{', np = sizeof pre - 1 - skip;
        size_t at = plain.len + np;
        if (at + inner.len > plain.cap)
            return tool_error(c, "Tool output exceeds the configured limit", 40);
        memmove(plain.buf + at, plain.buf + start, inner.len);
        memcpy(plain.buf + plain.len, pre + skip, np);
        w = plain;
        w.has_item |= (uint32_t)1 << (w.depth - 1);     /* the result has a field now */
        w.len = at + inner.len;
        if (w.cap - w.len < 2) w.err = MCP_W_FULL;
        else {
            memcpy(w.buf + w.len, "}]", 2);
            w.len += 2;
        }
    } else {
        size_t end = start + inner.len;
        w.len = end;
        w.after_key = 0;
        /* Serialized copy for clients that only read text content. */
        text_content(&w, w.buf + start, inner.len);
        if (c->legacy && w.buf[start] != '{' && !w.err) {
            /* 2025-11-25: structuredContent is an object only; another value goes as its text
             * copy alone. Drop the key and the value: the content follows them, so it slides
             * back over them, without its comma when nothing came before the key. */
            size_t from = end + (w.buf[plain.len] == ',' ? 0 : 1);
            memmove(w.buf + plain.len, w.buf + from, w.len - from);
            w.len -= from - plain.len;
        }
    }
    if (w.err == MCP_W_FULL)
        return tool_error(c, "Tool output exceeds the configured limit", 40);
    mcp_w_key(&w, "isError");
    mcp_w_bool(&w, 0);
    return result_end(c, &w);
}

static int do_call(call *c, const mcp_meta *meta, int params)
{
    static const mcp_node empty_node = { 0, 2, 1, MCP_J_OBJ };
    mcp_doc empty;
    const mcp_doc *ad = &c->d;
    const mcp_tool *t = NULL;
    const char *why;
    mcp_span args_raw;
    void *hold = NULL;
    int name = mcp_json_get(&c->d, params, "name");
    int args = mcp_json_get(&c->d, params, "arguments");
    int i, key;

    if (c->legacy) meta = NULL;                 /* header mirroring is modern only */
    if (meta && !meta->name.p)
        return fail(c, 400, MCP_E_HEADER, "Missing required header: Mcp-Name");
    if (!is(c, name, MCP_J_STR))
        return fail(c, 400, MCP_E_PARAMS, "params.name must be a string");
    if (meta && !header_eq(c, meta->name, name))
        return fail(c, 400, MCP_E_HEADER, "Mcp-Name header does not match params.name");
    if (args >= 0 && !is(c, args, MCP_J_OBJ))
        return fail(c, 400, MCP_E_PARAMS, "params.arguments must be an object");

    for (i = 0; i < c->s->tool_count && !t; i++)
        if (mcp_json_str_eq(&c->d, name, c->s->tools[i]->name, strlen(c->s->tools[i]->name)))
            t = c->s->tools[i];
    if (!t && c->s->dir) t = c->s->dir->find(c->s->dir->ctx, &c->d, name, &hold);
    if (!t || !t->exposed) {
        if (hold) c->s->dir->drop(c->s->dir->ctx, hold);
        return fail(c, 200, MCP_E_PARAMS, "Unknown tool");
    }

    if (args < 0) {
        empty.text = "{}";
        empty.nodes = &empty_node;
        empty.count = 1;
        ad = &empty;
        args = 0;
    }
    args_raw = mcp_json_raw(ad, args);
    if ((why = mcp_schema_validate(&t->schema, ad, args, &key)) != NULL) {
        char msg[160];
        const mcp_doc *sd = &t->schema;
        size_t n = 0;
        append(msg, sizeof msg, &n, "Invalid arguments: ");
        append(msg, sizeof msg, &n, why);
        if (key >= 0) {
            char kb[64];
            long kn = mcp_json_str_copy(sd, key, kb, sizeof kb - 1);
            if (kn >= 0) {
                kb[kn] = 0;
                append(msg, sizeof msg, &n, ": ");
                append(msg, sizeof msg, &n, kb);
            }
        }
        if (hold) c->s->dir->drop(c->s->dir->ctx, hold);
        return tool_error(c, msg, n);
    }

    if (!t->fn) {
        int d = c->s->dir->defer(c->s->dir->ctx, hold, t, args_raw, c->tok);
        c->s->dir->drop(c->s->dir->ctx, hold);
        if (d) return MCP_DEFERRED;
        return tool_error(c, "The provider is not accepting calls now", 39);
    }
    if (c->tok && c->tok->enter && !c->tok->enter(c->tok->ctx)) return MCP_DEFERRED;
    return emit(c, t->fn, t->user, ad, args);
}

static int starts(const call *c, int node, const char *pfx)
{
    /* Escaped spellings simply do not match, which is the safe direction. */
    mcp_span r = mcp_json_raw(&c->d, node);
    size_t n = strlen(pfx);
    return r.n >= n + 2 && !memcmp(r.p + 1, pfx, n);
}

static int span_is(mcp_span h, const char *v)
{
    size_t n = strlen(v);
    return h.p && h.n == n && !memcmp(h.p, v, n);
}

static void seen(const mcp_token *tok, int what)
{
    if (tok && tok->era) tok->era(tok->ctx, what);
}

/* The legacy era (2025-11-25): initialize, ping and the tools, answered on their own. */
static int legacy(call *c, int method, int params)
{
    mcp_writer w;
    if (mcp_json_str_eq(&c->d, method, "initialize", 10)) {
        /* Whatever legacy version was asked, 2025-11-25 is the answer: the client decides. */
        if (!is(c, mcp_json_get(&c->d, params, "protocolVersion"), MCP_J_STR))
            return fail(c, 200, MCP_E_PARAMS, "params.protocolVersion must be a string");
        result_begin(c, &w);
        mcp_w_key(&w, "protocolVersion");
        mcp_w_cstr(&w, MCP_LEGACY_VERSION);
        mcp_w_key(&w, "capabilities");
        mcp_w_obj(&w);
        mcp_w_key(&w, "tools");
        mcp_w_obj(&w);
        mcp_w_obj_end(&w);
        mcp_w_obj_end(&w);
        mcp_w_key(&w, "serverInfo");
        mcp_w_obj(&w);
        mcp_w_key(&w, "name");
        mcp_w_cstr(&w, c->s->name);
        mcp_w_key(&w, "version");
        mcp_w_cstr(&w, c->s->version);
        mcp_w_obj_end(&w);
        if (c->s->instructions) {
            mcp_w_key(&w, "instructions");
            mcp_w_cstr(&w, c->s->instructions);
        }
        return result_end(c, &w);
    }
    if (mcp_json_str_eq(&c->d, method, "ping", 4)) {
        result_begin(c, &w);
        return result_end(c, &w);
    }
    if (mcp_json_str_eq(&c->d, method, "tools/list", 10)) return do_list(c, params);
    if (mcp_json_str_eq(&c->d, method, "tools/call", 10)) return do_call(c, NULL, params);
    return fail(c, 200, MCP_E_METHOD, "Method not found");
}

int mcp_server_handle(mcp_server *s, const mcp_meta *meta, const mcp_token *tok,
                      const char *body, size_t len, char *out, size_t cap, size_t *out_len)
{
    call c;
    int r, v, id, method, params, m, ver, caps, info, init;
    int64_t dummy;

    memset(&c, 0, sizeof c);
    c.s = s;
    c.tok = tok;
    c.out = out;
    c.cap = cap;
    c.out_len = out_len;
    *out_len = 0;
    if (cap < MCP_MIN_OUT) return 500;

    r = mcp_json_parse(body, len, s->nodes, s->node_cap, &c.d);
    if (r == MCP_JSON_LIMIT)
        return fail(&c, 400, MCP_E_REQUEST, "Request exceeds structural limits");
    if (r != MCP_JSON_OK) return fail(&c, 400, MCP_E_PARSE, "Parse error");
    if (!is(&c, 0, MCP_J_OBJ))
        return fail(&c, 400, MCP_E_REQUEST, "Message must be a single JSON object");

    id = mcp_json_get(&c.d, 0, "id");
    if (id >= 0) {
        mcp_span raw = mcp_json_raw(&c.d, id);
        if ((!is(&c, id, MCP_J_STR) && !is(&c, id, MCP_J_NUM)) ||
            (is(&c, id, MCP_J_NUM) && mcp_json_int(&c.d, id, &dummy) == MCP_INT_NOT_INTEGRAL))
            return fail(&c, 400, MCP_E_REQUEST, "id must be a string or integer");
        if (raw.n > MCP_MAX_ID) return fail(&c, 400, MCP_E_REQUEST, "id too long");
        c.id = raw;
        if (tok && tok->id) tok->id(tok->ctx, raw);
    }
    v = mcp_json_get(&c.d, 0, "jsonrpc");
    if (!mcp_json_str_eq(&c.d, v, "2.0", 3))
        return fail(&c, 400, MCP_E_REQUEST, "jsonrpc must be \"2.0\"");
    method = mcp_json_get(&c.d, 0, "method");
    if (!is(&c, method, MCP_J_STR))
        return fail(&c, 400, MCP_E_REQUEST, "method must be a string");
    params = mcp_json_get(&c.d, 0, "params");
    if (params >= 0 && !is(&c, params, MCP_J_OBJ))
        return fail(&c, 400, MCP_E_PARAMS, "params must be an object");

    if (id < 0) {
        /* Notifications are accepted and ignored; nothing here executes. A
         * request method without an id is a malformed request. */
        if (starts(&c, method, "notifications/")) return 202;
        return fail(&c, 400, MCP_E_REQUEST, "request requires an id");
    }

    init = mcp_json_str_eq(&c.d, method, "initialize", 10);
    m = mcp_json_get(&c.d, params, "_meta");
    /* The era (ISSUE-0021): either modern _meta key makes the request modern (one missing key is
     * then an error, not a legacy request); without them, initialize, or a request whose
     * MCP-Protocol-Version header is 2025-11-25 or absent, is legacy. Another version in the
     * header of a request without modern keys is refused naming the versions served. */
    if (!(is(&c, m, MCP_J_OBJ) && (mcp_json_get(&c.d, m, META_VERSION) >= 0 || mcp_json_get(&c.d, m, META_CAPS) >= 0))) {
        mcp_span hv;
        hv.p = NULL;
        hv.n = 0;
        if (meta) hv = meta->version;
        if (s->no_legacy) {
            /* modern only: whatever is not a modern header is refused below for its version */
            if (init || !hv.p || !span_is(hv, MCP_PROTOCOL_VERSION)) seen(tok, MCP_SEEN_VERSION);
        } else if (init || !hv.p || span_is(hv, MCP_LEGACY_VERSION)) {
            c.legacy = 1;
            seen(tok, MCP_SEEN_LEGACY);
            return legacy(&c, method, params);
        } else if (!span_is(hv, MCP_PROTOCOL_VERSION)) {
            seen(tok, MCP_SEEN_VERSION);
            return hv.n <= 66 ? fail_s(&c, 400, MCP_E_VERSION, "Unsupported protocol version", hv, 0)
                              : fail(&c, 400, MCP_E_PARAMS, "Protocol version too long");
        }
    }
    /* Legacy clients learn the supported version from whichever error. */
    if (meta) {
        if (!meta->version.p)
            return fail(&c, 400, MCP_E_HEADER, init
                ? "initialize is not supported; this server implements " MCP_PROTOCOL_VERSION
                : "Missing required header: MCP-Protocol-Version");
        if (!meta->method.p)
            return fail(&c, 400, MCP_E_HEADER, init
                ? "initialize is not supported; this server implements " MCP_PROTOCOL_VERSION
                : "Missing required header: Mcp-Method");
        if (!header_eq(&c, meta->method, method))
            return fail(&c, 400, MCP_E_HEADER, "Mcp-Method header does not match method");
    }
    ver = is(&c, m, MCP_J_OBJ) ? mcp_json_get(&c.d, m, META_VERSION) : -1;
    if (!is(&c, ver, MCP_J_STR))
        return fail(&c, 400, MCP_E_PARAMS, init
            ? "initialize is not supported; this server implements " MCP_PROTOCOL_VERSION
            : "Missing _meta " META_VERSION);
    if (meta && !header_eq(&c, meta->version, ver))
        return fail(&c, 400, MCP_E_HEADER, "MCP-Protocol-Version header does not match _meta");
    if (!mcp_json_str_eq(&c.d, ver, MCP_PROTOCOL_VERSION, strlen(MCP_PROTOCOL_VERSION))) {
        seen(tok, MCP_SEEN_VERSION);
        return c.d.nodes[ver].len <= 66
            ? fail_v(&c, 400, MCP_E_VERSION, "Unsupported protocol version", ver)
            : fail(&c, 400, MCP_E_PARAMS, "Protocol version too long");
    }
    seen(tok, MCP_SEEN_MODERN);
    caps = mcp_json_get(&c.d, m, META_CAPS);
    if (!is(&c, caps, MCP_J_OBJ))
        return fail(&c, 400, MCP_E_PARAMS, "Missing _meta " META_CAPS);
    info = mcp_json_get(&c.d, m, META_CLIENT);
    if (info >= 0 && (!is(&c, info, MCP_J_OBJ) ||
                      !is(&c, mcp_json_get(&c.d, info, "name"), MCP_J_STR) ||
                      !is(&c, mcp_json_get(&c.d, info, "version"), MCP_J_STR)))
        return fail(&c, 400, MCP_E_PARAMS, "Malformed _meta " META_CLIENT);

    if (mcp_json_str_eq(&c.d, method, "server/discover", 15)) return do_discover(&c);
    if (mcp_json_str_eq(&c.d, method, "tools/list", 10)) return do_list(&c, params);
    if (mcp_json_str_eq(&c.d, method, "tools/call", 10)) return do_call(&c, meta, params);
    return fail(&c, 404, MCP_E_METHOD, init
        ? "initialize is not supported; this server implements " MCP_PROTOCOL_VERSION
        : "Method not found");
}

static int copy_value(void *user, const mcp_token *tok, const mcp_doc *a, int n, mcp_writer *w, const char **e)
{
    (void)tok; (void)a; (void)n; (void)e;
    mcp_w_raw(w, *(const mcp_span *)user);
    return 0;
}

int mcp_server_complete(mcp_server *s, mcp_span id, int legacy, mcp_span answer, int is_error,
                        char *out, size_t cap, size_t *out_len)
{
    call c;
    memset(&c, 0, sizeof c);
    c.s = s;
    c.id = id;
    c.legacy = legacy;
    c.out = out;
    c.cap = cap;
    c.out_len = out_len;
    *out_len = 0;
    if (is_error) return tool_error(&c, answer.p, answer.n);
    /* the value alone, without surrounding blanks; emit() checks it */
    while (answer.n && strchr(" \t\r\n", answer.p[0])) { answer.p++; answer.n--; }
    while (answer.n && strchr(" \t\r\n", answer.p[answer.n - 1])) answer.n--;
    return emit(&c, copy_value, &answer, NULL, 0);
}

int mcp_server_failure(mcp_span id, const char *msg, int effect, char *out, size_t cap, size_t *out_len)
{
    static const char *const known[] = { "none", "unknown", "happened" };
    call c;
    mcp_writer w;
    memset(&c, 0, sizeof c);
    c.id = id;
    c.out = out;
    c.cap = cap;
    c.out_len = out_len;
    envelope(&c, &w);
    mcp_w_key(&w, "error");
    mcp_w_obj(&w);
    mcp_w_key(&w, "code");
    mcp_w_int(&w, MCP_E_INTERNAL);
    mcp_w_key(&w, "message");
    mcp_w_cstr(&w, msg);
    mcp_w_key(&w, "data");
    mcp_w_obj(&w);
    mcp_w_key(&w, "effect");
    mcp_w_cstr(&w, known[effect]);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    mcp_w_obj_end(&w);
    return finish(&c, &w, 200);
}

int mcp_server_fits(mcp_server *s, char *out, size_t cap)
{
    char id[MCP_MAX_ID];
    size_t n = 0;
    call c;
    memset(id, 'i', sizeof id);
    id[0] = id[sizeof id - 1] = '"';
    memset(&c, 0, sizeof c);
    c.s = s;
    c.id.p = id;
    c.id.n = sizeof id;
    c.out = out;
    c.cap = cap - 32;                   /* a nextCursor */
    c.out_len = &n;
    return cap >= MCP_MIN_OUT && do_discover(&c) == 200 && do_list(&c, -1) == 200;
}
