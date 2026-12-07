#include "mcp_http.h"
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int ieq(mcp_span a, const char *b)
{
    size_t i;
    if (strlen(b) != a.n) return 0;
    for (i = 0; i < a.n; i++)
        if (lower((unsigned char)a.p[i]) != lower((unsigned char)b[i])) return 0;
    return 1;
}

static int eq(mcp_span a, const char *b)
{
    return strlen(b) == a.n && !memcmp(a.p, b, a.n);
}

static int tchar(unsigned char c)
{
    return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') ||
           (c && strchr("!#$%&'*+-.^_`|~", c) != NULL);
}

static mcp_span trim(mcp_span s)
{
    while (s.n && (s.p[0] == ' ' || s.p[0] == '\t')) { s.p++; s.n--; }
    while (s.n && (s.p[s.n - 1] == ' ' || s.p[s.n - 1] == '\t')) s.n--;
    return s;
}

long mcp_http_head_end(const char *b, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++) {
        if (b[i] != '\n') {
            if (b[i] == 0 || (i && b[i - 1] == '\r')) return -1;
            continue;
        }
        if (i == 0 || b[i - 1] != '\r') return -1;      /* bare LF */
        if (i == 1) return -1;                          /* empty request line */
        if (i >= 3 && b[i - 2] == '\n') return (long)(i + 1);
    }
    return 0;
}

/* Does a comma-separated media list admit type/subtype? */
static int accepts(mcp_span list, const char *full, const char *any)
{
    while (list.n) {
        mcp_span item = list, v;
        size_t i = 0;
        while (i < list.n && list.p[i] != ',') i++;
        item.n = i;
        list.p += i < list.n ? i + 1 : i;
        list.n -= i < list.n ? i + 1 : i;
        v = item;
        for (i = 0; i < v.n && v.p[i] != ';'; i++) ;
        v.n = i;
        v = trim(v);
        if (ieq(v, full) || ieq(v, any) || ieq(v, "*/*")) return 1;
    }
    return 0;
}

static int in_list(mcp_span v, const char *const *list)
{
    for (; list && *list; list++)
        if (ieq(v, *list)) return 1;
    return 0;
}

/* "http://" followed by an allowed Host is this endpoint's own origin. */
static int own_origin(mcp_span o, const char *const *hosts)
{
    mcp_span scheme;
    scheme.p = o.p;
    scheme.n = 7;
    if (o.n <= 7 || !ieq(scheme, "http://")) return 0;
    o.p += 7;
    o.n -= 7;
    return in_list(o, hosts);
}

int mcp_http_token_ok(const char *t)
{
    size_t n = 0, eqs = 0;
    if (!t) return 0;
    for (; t[n]; n++) {
        unsigned char c = (unsigned char)t[n];
        if (n >= MCP_TOKEN_MAX) return 0;
        if (c == '=') { eqs++; continue; }
        if (eqs) return 0;                              /* "=" only at the end */
        if (!((c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') || (c && strchr("-._~+/", c))))
            return 0;
    }
    return n >= MCP_TOKEN_MIN && eqs < n;
}

int mcp_http_bearer_ok(const char *token, mcp_span auth)
{
    size_t n = strlen(token), i;
    unsigned diff;
    mcp_span scheme;
    if (auth.n < 7) return 0;
    scheme.p = auth.p;
    scheme.n = 7;
    if (!ieq(scheme, "bearer ")) return 0;
    auth.p += 7;
    auth.n -= 7;
    while (auth.n && auth.p[0] == ' ') { auth.p++; auth.n--; }
    diff = auth.n != n;
    for (i = 0; i < n; i++)                             /* all of the token, whatever came */
        diff |= (unsigned)(unsigned char)token[i] ^ (unsigned)(unsigned char)(i < auth.n ? auth.p[i] : 0);
    return diff == 0;
}

int mcp_http_parse(const mcp_http_config *cfg, const char *buf, size_t head_len, mcp_http_req *q)
{
    const char *p = buf, *e = buf + head_len - 2;       /* before the blank line */
    mcp_span clen = { NULL, 0 }, te = { NULL, 0 }, expect = { NULL, 0 }, version, ct;
    const char *sp1, *sp2, *eol;
    size_t i;
    int count = 0;

    memset(q, 0, sizeof *q);
    eol = memchr(p, '\r', head_len);
    sp1 = memchr(p, ' ', (size_t)(eol - p));
    if (!sp1) return 400;
    sp2 = memchr(sp1 + 1, ' ', (size_t)(eol - sp1 - 1));
    if (!sp2) return 400;
    q->method.p = p;
    q->method.n = (size_t)(sp1 - p);
    q->target.p = sp1 + 1;
    q->target.n = (size_t)(sp2 - sp1 - 1);
    version.p = sp2 + 1;
    version.n = (size_t)(eol - sp2 - 1);
    if (!q->method.n || !q->target.n) return 400;
    for (i = 0; i < q->method.n; i++)
        if (!tchar((unsigned char)q->method.p[i])) return 400;
    for (i = 0; i < q->target.n; i++)
        if ((unsigned char)q->target.p[i] < 0x21 || (unsigned char)q->target.p[i] > 0x7E) return 400;
    if (version.n != 8 || memcmp(version.p, "HTTP/", 5)) return 400;
    if (!eq(version, "HTTP/1.1")) return 505;

    for (p = eol + 2; p < e; p = eol + 2) {
        mcp_span name, val, *slot = NULL;
        eol = memchr(p, '\r', (size_t)(e - p));
        if (!eol) return 400;
        if (++count > MCP_HTTP_MAX_HEADERS) return 431;
        name.p = p;
        while (p < eol && tchar((unsigned char)*p)) p++;
        name.n = (size_t)(p - name.p);
        /* Also rejects folded lines and space before the colon. */
        if (!name.n || p == eol || *p != ':') return 400;
        val.p = p + 1;
        val.n = (size_t)(eol - p - 1);
        val = trim(val);
        for (i = 0; i < val.n; i++) {
            unsigned char c = (unsigned char)val.p[i];
            if ((c < 0x20 && c != '\t') || c == 0x7F) return 400;
        }
        if (ieq(name, "content-length")) slot = &clen;
        else if (ieq(name, "transfer-encoding")) slot = &te;
        else if (ieq(name, "expect")) slot = &expect;
        else if (ieq(name, "host")) slot = &q->host;
        else if (ieq(name, "origin")) slot = &q->origin;
        else if (ieq(name, "content-type")) slot = &q->ctype;
        else if (ieq(name, "accept")) slot = &q->accept;
        else if (ieq(name, "authorization")) slot = &q->auth;
        else if (ieq(name, "mcp-protocol-version")) slot = &q->meta.version;
        else if (ieq(name, "mcp-method")) slot = &q->meta.method;
        else if (ieq(name, "mcp-name")) slot = &q->meta.name;
        if (!slot) continue;
        if (slot->p) return 400;        /* ambiguous duplicate */
        *slot = val;
    }

    if (te.p) return clen.p ? 400 : 501;
    if (!q->host.p) return 400;
    if (!in_list(q->host, cfg->hosts)) return 403;
    if (q->origin.p && !own_origin(q->origin, cfg->hosts) && !in_list(q->origin, cfg->origins))
        return 403;
    if (cfg->bearer && !mcp_http_bearer_ok(cfg->bearer, q->auth)) return 401;
    {                                   /* origin-form: the path, and a query this endpoint ignores */
        mcp_span path = q->target;
        for (i = 0; i < path.n && path.p[i] != '?'; i++) ;
        path.n = i;
        if (!eq(path, cfg->path)) return 404;
    }
    if (!eq(q->method, "POST")) return 405;
    ct = q->ctype;
    if (!ct.p) return 415;
    for (i = 0; i < ct.n && ct.p[i] != ';'; i++) ;
    ct.n = i;
    if (!ieq(trim(ct), "application/json")) return 415;
    if (q->accept.p && !accepts(q->accept, "application/json", "application/*")) return 406;
    if (!clen.p) return 411;
    if (!clen.n) return 400;
    for (i = 0; i < clen.n; i++) {
        if (clen.p[i] < '0' || clen.p[i] > '9') return 400;
        if (q->content_length <= cfg->max_body)
            q->content_length = q->content_length * 10 + (size_t)(clen.p[i] - '0');
    }
    if (q->content_length > cfg->max_body) return 413;
    if (expect.p) {
        if (!ieq(expect, "100-continue")) return 417;
        q->expect_continue = 1;
    }
    return 0;
}

static const char *reason(int s)
{
    switch (s) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 406: return "Not Acceptable";
    case 408: return "Request Timeout";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 415: return "Unsupported Media Type";
    case 417: return "Expectation Failed";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 504: return "Gateway Timeout";
    case 505: return "HTTP Version Not Supported";
    }
    return "Internal Server Error";
}

static char *add(char *p, const char *s)
{
    size_t n = strlen(s);
    memcpy(p, s, n);
    return p + n;
}

size_t mcp_http_head(char buf[MCP_HTTP_HEAD_MAX], int status, size_t body_len)
{
    char num[24], *p = buf;
    int i = 23;
    p = add(p, "HTTP/1.1 ");
    *p++ = (char)('0' + status / 100);
    *p++ = (char)('0' + status / 10 % 10);
    *p++ = (char)('0' + status % 10);
    *p++ = ' ';
    p = add(p, reason(status));
    p = add(p, "\r\nConnection: close\r\nCache-Control: no-store\r\n");
    if (status == 405) p = add(p, "Allow: POST\r\n");
    if (status == 401) p = add(p, "WWW-Authenticate: Bearer realm=\"mcp\"\r\n");
    if (body_len) p = add(p, "Content-Type: application/json\r\n");
    p = add(p, "Content-Length: ");
    num[i] = 0;
    do { num[--i] = (char)('0' + (int)(body_len % 10)); body_len /= 10; } while (body_len);
    p = add(p, num + i);
    p = add(p, "\r\n\r\n");
    return (size_t)(p - buf);
}
