#include "mcp_json.h"
#include <string.h>

/* ---- reader ---- */

/* Length of the valid UTF-8 sequence at s, or 0. */
static int utf8_len(const unsigned char *s, size_t n)
{
    unsigned char c = s[0];
    if (c < 0x80) return 1;
    if (c < 0xC2) return 0;
    if (c < 0xE0) return n >= 2 && (s[1] & 0xC0) == 0x80 ? 2 : 0;
    if (c < 0xF0) {
        if (n < 3 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return 0;
        if (c == 0xE0 && s[1] < 0xA0) return 0;
        if (c == 0xED && s[1] > 0x9F) return 0;
        return 3;
    }
    if (c > 0xF4) return 0;
    if (n < 4 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80) return 0;
    if (c == 0xF0 && s[1] < 0x90) return 0;
    if (c == 0xF4 && s[1] > 0x8F) return 0;
    return 4;
}

static int hex4(const char *s, size_t n, uint32_t *out)
{
    uint32_t v = 0;
    int i;
    if (n < 4) return 0;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

/* Scans a string lexeme at *pos (on the opening quote). */
static int scan_string(const char *t, size_t len, size_t *pos)
{
    size_t i = *pos + 1;
    while (i < len) {
        unsigned char c = (unsigned char)t[i];
        if (c == '"') { *pos = i + 1; return 1; }
        if (c < 0x20) return 0;
        if (c == '\\') {
            uint32_t u, lo;
            if (++i >= len) return 0;
            switch (t[i]) {
            case '"': case '\\': case '/': case 'b': case 'f': case 'n': case 'r': case 't':
                i++;
                break;
            case 'u':
                if (!hex4(t + i + 1, len - i - 1, &u)) return 0;
                i += 5;
                if (u >= 0xDC00 && u <= 0xDFFF) return 0;
                if (u >= 0xD800 && u <= 0xDBFF) {
                    if (len - i < 6 || t[i] != '\\' || t[i + 1] != 'u' ||
                        !hex4(t + i + 2, len - i - 2, &lo) || lo < 0xDC00 || lo > 0xDFFF)
                        return 0;
                    i += 6;
                }
                break;
            default:
                return 0;
            }
        } else {
            int n = utf8_len((const unsigned char *)t + i, len - i);
            if (!n) return 0;
            i += (size_t)n;
        }
    }
    return 0;
}

static int digit(const char *t, size_t len, size_t i)
{
    return i < len && t[i] >= '0' && t[i] <= '9';
}

static int scan_number(const char *t, size_t len, size_t *pos)
{
    size_t i = *pos;
    if (t[i] == '-') i++;
    if (!digit(t, len, i)) return 0;
    if (t[i] == '0') i++;
    else while (digit(t, len, i)) i++;
    if (i < len && t[i] == '.') {
        i++;
        if (!digit(t, len, i)) return 0;
        while (digit(t, len, i)) i++;
    }
    if (i < len && (t[i] == 'e' || t[i] == 'E')) {
        i++;
        if (i < len && (t[i] == '+' || t[i] == '-')) i++;
        if (!digit(t, len, i)) return 0;
        while (digit(t, len, i)) i++;
    }
    *pos = i;
    return 1;
}

static size_t skip_ws(const char *t, size_t len, size_t i)
{
    while (i < len && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) i++;
    return i;
}

static int scan_word(const char *t, size_t len, size_t *pos, const char *w)
{
    size_t n = strlen(w);
    if (len - *pos < n || memcmp(t + *pos, w, n) != 0) return 0;
    *pos += n;
    return 1;
}

int mcp_json_parse(const char *t, size_t len, mcp_node *nodes, int cap, mcp_doc *doc)
{
    enum { VALUE, FIRST_VALUE, KEY, FIRST_KEY, AFTER } st = VALUE;
    uint16_t stack[MCP_JSON_MAX_DEPTH];
    int depth = 0, count = 0;
    size_t i = 0;

    if (len > MCP_JSON_MAX_INPUT) return MCP_JSON_LIMIT;
    if (cap > 0xFFFF) cap = 0xFFFF;
    doc->text = t;
    doc->nodes = nodes;
    doc->count = 0;

    for (;;) {
        mcp_node *n;
        size_t start;
        char c;

        i = skip_ws(t, len, i);
        if (st == AFTER && depth == 0) {
            if (i != len) return MCP_JSON_SYNTAX;
            doc->count = count;
            return MCP_JSON_OK;
        }
        if (i >= len) return MCP_JSON_SYNTAX;
        c = t[i];

        if (st == AFTER || (st == FIRST_VALUE && c == ']') || (st == FIRST_KEY && c == '}')) {
            mcp_node *p = &nodes[stack[depth - 1]];
            if (st == AFTER && c == ',') {
                st = p->type == MCP_J_OBJ ? KEY : VALUE;
                i++;
                continue;
            }
            if (c != (p->type == MCP_J_OBJ ? '}' : ']')) return MCP_JSON_SYNTAX;
            i++;
            p->len = (uint32_t)(i - p->off);
            p->end = (uint16_t)count;
            depth--;
            st = AFTER;
            continue;
        }

        if (count >= cap) return MCP_JSON_LIMIT;
        n = &nodes[count];
        start = i;
        n->off = (uint32_t)i;

        if (st == KEY || st == FIRST_KEY) {
            int k = stack[depth - 1] + 1;
            if (c != '"' || !scan_string(t, len, &i)) return MCP_JSON_SYNTAX;
            n->type = MCP_J_STR;
            n->len = (uint32_t)(i - start);
            n->end = (uint16_t)(count + 1);
            while (k < count) {
                if (mcp_json_str_eq_node(doc, k, doc, count)) return MCP_JSON_SYNTAX;
                k = nodes[k + 1].end;
            }
            count++;
            i = skip_ws(t, len, i);
            if (i >= len || t[i] != ':') return MCP_JSON_SYNTAX;
            i++;
            st = VALUE;
            continue;
        }

        if (c == '{' || c == '[') {
            if (depth >= MCP_JSON_MAX_DEPTH) return MCP_JSON_LIMIT;
            n->type = c == '{' ? MCP_J_OBJ : MCP_J_ARR;
            stack[depth++] = (uint16_t)count++;
            i++;
            st = c == '{' ? FIRST_KEY : FIRST_VALUE;
            continue;
        }
        if (c == '"') {
            if (!scan_string(t, len, &i)) return MCP_JSON_SYNTAX;
            n->type = MCP_J_STR;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            if (!scan_number(t, len, &i)) return MCP_JSON_SYNTAX;
            n->type = MCP_J_NUM;
        } else if (scan_word(t, len, &i, "true")) n->type = MCP_J_TRUE;
        else if (scan_word(t, len, &i, "false")) n->type = MCP_J_FALSE;
        else if (scan_word(t, len, &i, "null")) n->type = MCP_J_NULL;
        else return MCP_JSON_SYNTAX;
        n->len = (uint32_t)(i - start);
        n->end = (uint16_t)++count;
        st = AFTER;
    }
}

/* Iterates the decoded bytes of an already validated string lexeme. */
typedef struct { const char *p, *e; unsigned char pend[4]; int np, ip; } str_it;

static void it_init(str_it *it, const mcp_doc *d, int node)
{
    const mcp_node *n = &d->nodes[node];
    it->p = d->text + n->off + 1;
    it->e = d->text + n->off + n->len - 1;
    it->np = it->ip = 0;
}

static int it_next(str_it *it)      /* byte or -1 */
{
    uint32_t u = 0, lo = 0;
    char c;
    if (it->ip < it->np) return it->pend[it->ip++];
    if (it->p >= it->e) return -1;
    if (*it->p != '\\') return (unsigned char)*it->p++;
    c = it->p[1];
    it->p += 2;
    switch (c) {
    case 'b': return 8;
    case 'f': return 12;
    case 'n': return 10;
    case 'r': return 13;
    case 't': return 9;
    case 'u': break;
    default: return (unsigned char)c;
    }
    hex4(it->p, 4, &u);
    it->p += 4;
    if (u >= 0xD800 && u <= 0xDBFF) {
        hex4(it->p + 2, 4, &lo);
        it->p += 6;
        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
    }
    if (u < 0x80) return (int)u;
    it->ip = it->np = 0;
    if (u < 0x800) it->pend[it->np++] = (unsigned char)(0xC0 | (u >> 6));
    else {
        if (u < 0x10000) it->pend[it->np++] = (unsigned char)(0xE0 | (u >> 12));
        else {
            it->pend[it->np++] = (unsigned char)(0xF0 | (u >> 18));
            it->pend[it->np++] = (unsigned char)(0x80 | ((u >> 12) & 0x3F));
        }
        it->pend[it->np++] = (unsigned char)(0x80 | ((u >> 6) & 0x3F));
    }
    it->pend[it->np++] = (unsigned char)(0x80 | (u & 0x3F));
    return it->pend[it->ip++];
}

int mcp_json_str_eq(const mcp_doc *d, int node, const char *s, size_t n)
{
    str_it it;
    size_t i;
    if (node < 0 || d->nodes[node].type != MCP_J_STR) return 0;
    it_init(&it, d, node);
    for (i = 0; i < n; i++)
        if (it_next(&it) != (unsigned char)s[i]) return 0;
    return it_next(&it) == -1;
}

int mcp_json_str_eq_node(const mcp_doc *a, int na, const mcp_doc *b, int nb)
{
    str_it x, y;
    int c;
    it_init(&x, a, na);
    it_init(&y, b, nb);
    do {
        c = it_next(&x);
        if (c != it_next(&y)) return 0;
    } while (c != -1);
    return 1;
}

int mcp_json_get(const mcp_doc *d, int obj, const char *key)
{
    size_t n = strlen(key);
    int k, end;
    if (obj < 0 || d->nodes[obj].type != MCP_J_OBJ) return -1;
    end = d->nodes[obj].end;
    for (k = obj + 1; k < end; k = d->nodes[k + 1].end)
        if (mcp_json_str_eq(d, k, key, n)) return k + 1;
    return -1;
}

size_t mcp_json_str_chars(const mcp_doc *d, int node)
{
    str_it it;
    size_t n = 0;
    int c;
    it_init(&it, d, node);
    while ((c = it_next(&it)) != -1)
        if ((c & 0xC0) != 0x80) n++;
    return n;
}

long mcp_json_str_copy(const mcp_doc *d, int node, char *buf, size_t cap)
{
    str_it it;
    size_t n = 0;
    int c;
    it_init(&it, d, node);
    while ((c = it_next(&it)) != -1) {
        if (n >= cap) return -1;
        buf[n++] = (char)c;
    }
    return (long)n;
}

mcp_span mcp_json_raw(const mcp_doc *d, int node)
{
    mcp_span s;
    s.p = d->text + d->nodes[node].off;
    s.n = d->nodes[node].len;
    return s;
}

int mcp_json_int(const mcp_doc *d, int node, int64_t *out)
{
    mcp_span s = mcp_json_raw(d, node);
    const char *p = s.p, *e = s.p + s.n, *m, *mend;
    int neg = 0, eneg = 0, seen = 0, range;
    int32_t ex = 0, frac = 0, tz = 0;
    uint64_t v = 0, lim;

    if (*p == '-') { neg = 1; p++; }
    m = p;
    while (p < e && *p != 'e' && *p != 'E') p++;
    mend = p;
    if (p < e) {
        p++;
        if (*p == '+') p++;
        else if (*p == '-') { eneg = 1; p++; }
        for (; p < e; p++)
            if (ex < 100000000) ex = ex * 10 + (*p - '0');
        if (eneg) ex = -ex;
    }
    /* Trailing zeros of the digit sequence move into the exponent. */
    for (p = mend; p > m; p--) {
        if (p[-1] == '.') continue;
        if (p[-1] != '0') break;
        tz++;
    }
    for (p = m; p < mend; p++) {
        if (*p == '.') seen = 1;
        else if (seen) frac++;
    }
    for (p = m; p < mend && (*p == '0' || *p == '.'); p++) ;
    if (p == mend) { *out = 0; return MCP_INT_OK; }
    ex = ex - frac + tz;
    if (ex < 0) return MCP_INT_NOT_INTEGRAL;

    range = neg ? MCP_INT_BELOW : MCP_INT_ABOVE;
    lim = (uint64_t)INT64_MAX + (neg ? 1u : 0u);
    {
        const char *q;
        int32_t left = -tz;
        for (q = p; q < mend; q++) if (*q != '.') left++;
        for (; left > 0; p++) {
            if (*p == '.') continue;
            if (v > (lim - (uint64_t)(*p - '0')) / 10) return range;
            v = v * 10 + (uint64_t)(*p - '0');
            left--;
        }
    }
    for (; ex > 0; ex--) {
        if (v > lim / 10) return range;
        v *= 10;
    }
    *out = neg ? (v == lim ? INT64_MIN : -(int64_t)v) : (int64_t)v;
    return MCP_INT_OK;
}

/* ---- writer ---- */

void mcp_w_init(mcp_writer *w, char *buf, size_t cap)
{
    memset(w, 0, sizeof *w);
    w->buf = buf;
    w->cap = cap;
}

static void put(mcp_writer *w, const char *s, size_t n)
{
    if (w->err) return;
    if (n > w->cap - w->len) { w->err = MCP_W_FULL; return; }
    memcpy(w->buf + w->len, s, n);
    w->len += n;
}

static void misuse(mcp_writer *w)
{
    if (!w->err) w->err = MCP_W_MISUSE;
}

static uint32_t top(const mcp_writer *w) { return (uint32_t)1 << (w->depth - 1); }

static void before_value(mcp_writer *w)
{
    if (w->depth == 0) {
        if (w->done) misuse(w);
        w->done = 1;
        return;
    }
    if (w->is_obj & top(w)) {
        if (!w->after_key) misuse(w);
        w->after_key = 0;
        return;
    }
    if (w->has_item & top(w)) put(w, ",", 1);
    w->has_item |= top(w);
}

static void open_level(mcp_writer *w, int obj)
{
    before_value(w);
    if (w->depth >= 32) misuse(w);
    if (w->err) return;
    w->depth++;
    if (obj) w->is_obj |= top(w);
    else w->is_obj &= ~top(w);
    w->has_item &= ~top(w);
    put(w, obj ? "{" : "[", 1);
}

static void close_level(mcp_writer *w, int obj)
{
    if (w->err) return;
    if (w->depth == 0 || w->after_key || !(w->is_obj & top(w)) != !obj) {
        misuse(w);
        return;
    }
    put(w, obj ? "}" : "]", 1);
    w->depth--;
}

void mcp_w_obj(mcp_writer *w) { open_level(w, 1); }
void mcp_w_obj_end(mcp_writer *w) { close_level(w, 1); }
void mcp_w_arr(mcp_writer *w) { open_level(w, 0); }
void mcp_w_arr_end(mcp_writer *w) { close_level(w, 0); }

static void put_escaped(mcp_writer *w, const char *s, size_t n, int latin1)
{
    static const char hex[] = "0123456789abcdef";
    size_t i = 0;
    put(w, "\"", 1);
    while (i < n && !w->err) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') {
            char b[2];
            b[0] = '\\';
            b[1] = (char)c;
            put(w, b, 2);
            i++;
        } else if (c < 0x20 || c == 0x7F) {
            char b[6] = { '\\', 'u', '0', '0', 0, 0 };
            b[4] = hex[c >> 4];
            b[5] = hex[c & 15];
            put(w, b, 6);
            i++;
        } else if (c >= 0x80 && latin1) {
            char b[2];
            b[0] = (char)(0xC0 | (c >> 6));
            b[1] = (char)(0x80 | (c & 0x3F));
            put(w, b, 2);
            i++;
        } else {
            int k = utf8_len((const unsigned char *)s + i, n - i);
            if (!k) { w->err = MCP_W_BAD_UTF8; return; }
            put(w, s + i, (size_t)k);
            i += (size_t)k;
        }
    }
    put(w, "\"", 1);
}

void mcp_w_key(mcp_writer *w, const char *key)
{
    if (w->err) return;
    if (w->depth == 0 || !(w->is_obj & top(w)) || w->after_key) {
        misuse(w);
        return;
    }
    if (w->has_item & top(w)) put(w, ",", 1);
    w->has_item |= top(w);
    put_escaped(w, key, strlen(key), 0);
    put(w, ":", 1);
    w->after_key = 1;
}

void mcp_w_str(mcp_writer *w, const char *s, size_t n)
{
    before_value(w);
    put_escaped(w, s, n, 0);
}

void mcp_w_cstr(mcp_writer *w, const char *s) { mcp_w_str(w, s, strlen(s)); }

void mcp_w_latin1(mcp_writer *w, const char *s, size_t n)
{
    before_value(w);
    put_escaped(w, s, n, 1);
}

void mcp_w_int(mcp_writer *w, int64_t v)
{
    char b[20];
    int i = 20;
    uint64_t u = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    do { b[--i] = (char)('0' + (int)(u % 10)); u /= 10; } while (u);
    if (v < 0) b[--i] = '-';
    before_value(w);
    put(w, b + i, (size_t)(20 - i));
}

void mcp_w_raw(mcp_writer *w, mcp_span j)
{
    before_value(w);
    w->raw = 1;
    put(w, j.p, j.n);
}

static void word(mcp_writer *w, const char *s)
{
    before_value(w);
    put(w, s, strlen(s));
}

void mcp_w_bool(mcp_writer *w, int v) { word(w, v ? "true" : "false"); }
void mcp_w_null(mcp_writer *w) { word(w, "null"); }
