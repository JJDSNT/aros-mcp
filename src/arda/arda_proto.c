#include "arda_proto.h"
#include <string.h>

int arda_request_ok(const char *line)
{
    size_t n = 0;
    if (!line) return 0;
    for (; line[n]; n++) {
        unsigned char c = (unsigned char)line[n];
        if (n >= ARDA_MAX_LINE) return 0;
        if (c != '\t' && (c < 0x20 || c > 0x7E)) return 0;   /* CR, LF and the rest */
    }
    return n > 0;
}

void arda_rx_init(arda_rx *rx, char *buf, size_t cap)
{
    memset(rx, 0, sizeof *rx);
    rx->buf = buf;
    rx->cap = cap;
}

/* A whole line is in buf[rx->line .. rx->len), NUL already put at rx->len. */
static int line_done(arda_rx *rx)
{
    char *l = rx->buf + rx->line;
    size_t n = rx->len - rx->line;
    if (n && l[n - 1] == '\r') l[--n] = 0, rx->len--;          /* a trailing CR goes */
    if (rx->st == 0) {                                          /* the first line */
        if (!strcmp(l, "OK")) { rx->kind = ARDA_OK_BODY; rx->st = 1; rx->body = rx->len + 1; return ARDA_MORE; }
        if (!strncmp(l, "OK ", 3) && n > 3) { rx->kind = ARDA_OK_LINE; rx->text = rx->line + 3; return ARDA_DONE; }
        if (!strncmp(l, "ERR ", 4)) {
            size_t i = 4;
            int code = 0, digits = 0;
            while (l[i] >= '0' && l[i] <= '9' && digits < 4) code = code * 10 + (l[i++] - '0'), digits++;
            if (!digits || (l[i] && l[i] != ' ')) return ARDA_BAD;
            rx->kind = ARDA_ERR;
            rx->code = code;
            rx->text = rx->line + (l[i] ? i + 1 : i);
            return ARDA_DONE;
        }
        return ARDA_BAD;
    }
    if (!strcmp(l, "END")) return ARDA_DONE;
    if (!strcmp(l, "END TRUNCATED")) { rx->truncated = 1; return ARDA_DONE; }
    if (!n) return ARDA_MORE;                                   /* an empty line carries nothing */
    rx->lines++;
    return ARDA_MORE;
}

int arda_rx_feed(arda_rx *rx, const char *p, size_t n)
{
    size_t i;
    if (!n) return ARDA_BAD;                                    /* closed before the response was whole */
    for (i = 0; i < n; i++) {
        int r;
        if (p[i] != '\n') {
            if (rx->len + 2 > rx->cap) return ARDA_LIMIT;       /* room for this byte and a NUL */
            rx->buf[rx->len++] = p[i];
            continue;
        }
        rx->buf[rx->len] = 0;
        r = line_done(rx);
        if (r != ARDA_MORE) {
            if (r == ARDA_DONE && i + 1 < n) return ARDA_BAD;   /* bytes beyond the response: not asked for */
            return r;
        }
        if (rx->len == rx->line) { continue; }                  /* empty line dropped */
        rx->len++;                                              /* keep its NUL */
        rx->line = rx->len;
    }
    return ARDA_MORE;
}

const char *arda_rx_text(const arda_rx *rx)
{
    return rx->kind == ARDA_OK_LINE || rx->kind == ARDA_ERR ? rx->buf + rx->text : "";
}

const char *arda_rx_line(const arda_rx *rx, const char *prev)
{
    const char *l;
    if (rx->kind != ARDA_OK_BODY || !rx->lines) return NULL;
    l = prev ? prev + strlen(prev) + 1 : rx->buf + rx->body;
    if (l >= rx->buf + rx->line) return NULL;                   /* the terminator line is not a body line */
    return l;
}

static int keychar(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

int arda_fields(const char *line, arda_field_fn fn, void *ctx)
{
    const char *p = line, *key = NULL, *val = NULL;
    size_t klen = 0, vlen = 0;
    int told = 0, first = 1;
    while (*p) {
        const char *w = p, *eq = NULL;
        size_t wl;
        while (*p == ' ') p++;
        if (!*p) break;
        w = p;
        if (*p == '"') { do p++; while (*p && *p != '"'); if (*p) p++; }    /* a quoted word */
        else while (*p && *p != ' ') { if (*p == '=' && !eq) eq = p; if (eq && p[0] == '=' && p[1] == '"') { p++; do p++; while (*p && *p != '"'); if (*p) p++; break; } p++; }
        wl = (size_t)(p - w);
        if (eq && eq > w) {                                     /* KEY=VALUE, if the key is a key */
            const char *k;
            for (k = w; k < eq && keychar(*k); k++) ;
            if (k != eq) eq = NULL;
        } else eq = NULL;
        if (eq) {
            if (key) { fn(ctx, key, klen, val, vlen); told++; }
            key = w; klen = (size_t)(eq - w);
            val = eq + 1; vlen = (size_t)(p - val);
            if (vlen >= 2 && val[0] == '"' && val[vlen - 1] == '"') val++, vlen -= 2;
        } else if (first && !key) {                             /* the record's tag */
            fn(ctx, NULL, 0, w, wl);
            told++;
        } else if (key) {                                       /* a value with blanks goes on */
            vlen = (size_t)(p - val);
        }
        first = 0;
    }
    if (key) { fn(ctx, key, klen, val, vlen); told++; }
    return told;
}
