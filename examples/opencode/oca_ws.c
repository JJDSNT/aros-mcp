/* oca_ws - see oca_ws.h. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "oca_ws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define GUID "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

void oca_sha1(const unsigned char *m, size_t n, unsigned char out[20])
{
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    uint64_t bits = (uint64_t)n * 8;
    size_t total = ((n + 8) / 64 + 1) * 64, off, i;
    for (off = 0; off < total; off += 64) {
        unsigned char b[64];
        uint32_t w[80], a, bb, c, d, e, f, k, t;
        for (i = 0; i < 64; i++) {
            size_t q = off + i;
            b[i] = (unsigned char)(q < n ? m[q] : q == n ? 0x80u : q >= total - 8 ? (unsigned)(bits >> (8 * (total - 1 - q))) & 0xFFu : 0u);
        }
        for (i = 0; i < 16; i++)
            w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
        for (i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        a = h[0]; bb = h[1]; c = h[2]; d = h[3]; e = h[4];
        for (i = 0; i < 80; i++) {
            if (i < 20) { f = (bb & c) | (~bb & d); k = 0x5A827999u; }
            else if (i < 40) { f = bb ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (bb & c) | (bb & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = bb ^ c ^ d; k = 0xCA62C1D6u; }
            t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(bb, 30); bb = a; a = t;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
    }
    for (i = 0; i < 20; i++) out[i] = (unsigned char)(h[i / 4] >> (24 - 8 * (i % 4)));
}

size_t oca_b64(const unsigned char *in, size_t n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i, o = 0;
    for (i = 0; i + 2 < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (uint32_t)in[i + 1] << 8 | in[i + 2];
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63]; out[o++] = t[(v >> 6) & 63]; out[o++] = t[v & 63];
    }
    if (i < n) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0);
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63];
        out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
        out[o++] = '=';
    }
    out[o] = 0;
    return o;
}

int oca_utf8_ok(const char *s, size_t n)
{
    const unsigned char *u = (const unsigned char *)s;
    size_t i = 0;
    while (i < n) {
        unsigned c = u[i], need, min;
        uint32_t cp;
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0) { need = 1; cp = c & 0x1F; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { need = 2; cp = c & 0x0F; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { need = 3; cp = c & 0x07; min = 0x10000; }
        else return 0;
        if (n - i <= need) return 0;
        for (unsigned k = 1; k <= need; k++) {
            if ((u[i + k] & 0xC0) != 0x80) return 0;
            cp = cp << 6 | (u[i + k] & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
        i += need + 1;
    }
    return 1;
}

static void fail(oca_ws *w, const char *why)
{
    if (!w->why[0]) snprintf(w->why, sizeof w->why, "%s", why);
}

/* 1 ready, 0 deadline, -2 stopped. */
static int wait_fd(oca_ws *w, int forwrite, uint32_t deadline)
{
    for (;;) {
        fd_set r, wr;
        int32_t left = (int32_t)(deadline - plat_ms(w->p)), bits;
        if (left <= 0) return 0;
        FD_ZERO(&r); FD_ZERO(&wr);
        FD_SET(w->fd, forwrite ? &wr : &r);
        bits = plat_select(w->p, w->fd + 1, &r, &wr, left > 250 ? 250 : left);
        if (bits & PLAT_BREAK) return -2;
        if (FD_ISSET(w->fd, forwrite ? &wr : &r)) return 1;
    }
}

static int send_all(oca_ws *w, const char *b, size_t n, uint32_t deadline)
{
    while (n) {
        long k = plat_send(w->p, w->fd, b, n);
        if (k > 0) { b += k; n -= (size_t)k; continue; }
        if (k != PLAT_AGAIN) { fail(w, "send failed"); return -1; }
        k = wait_fd(w, 1, deadline);
        if (k == 0) { fail(w, "send timed out"); return -1; }
        if (k < 0) return -2;
    }
    return 0;
}

static void drop(oca_ws *w)
{
    if (w->fd >= 0) plat_close(w->p, w->fd);
    w->fd = -1;
    w->state = OCA_WS_CLOSED;
}

static int frame(oca_ws *w, int op, const char *s, size_t n, uint32_t deadline)
{
    unsigned char key[4];
    size_t h = 2, i;
    if (w->fd < 0) return -1;
    if (n + 14 > sizeof w->o) { fail(w, "frame too large to send"); return -1; }
    w->o[0] = (char)(0x80 | op);
    if (n < 126) w->o[1] = (char)(0x80 | n);
    else if (n < 65536) { w->o[1] = (char)(0x80 | 126); w->o[2] = (char)(n >> 8); w->o[3] = (char)n; h = 4; }
    else {
        w->o[1] = (char)(0x80 | 127);
        for (i = 0; i < 8; i++) w->o[2 + i] = (char)((uint64_t)n >> (56 - 8 * i));
        h = 10;
    }
    arc4random_buf(key, 4);                     /* a fresh masking key for every frame */
    memcpy(w->o + h, key, 4);
    for (i = 0; i < n; i++) w->o[h + 4 + i] = (char)(s[i] ^ key[i & 3]);
    return send_all(w, w->o, h + 4 + n, deadline);
}

static int hdr_has(const char *head, const char *name, const char *want, int token)
{
    size_t nl = strlen(name);
    const char *l = strstr(head, "\r\n");
    while (l && l[2]) {
        const char *s = l + 2, *e = strstr(s, "\r\n"), *v;
        if (!e) break;
        if ((size_t)(e - s) > nl && s[nl] == ':' && !strncasecmp(s, name, nl)) {
            for (v = s + nl + 1; *v == ' ' || *v == '\t'; v++) ;
            if (!token) return (size_t)(e - v) == strlen(want) && !strncmp(v, want, (size_t)(e - v));
            for (; v < e; v++)
                if (!strncasecmp(v, want, strlen(want))) return 1;
        }
        l = e;
    }
    return 0;
}

int oca_ws_connect(oca_ws *w, plat *p, uint32_t ip, uint16_t port, const char *host, const char *path_query,
                   const char *auth, long timeout_ms)
{
    unsigned char nonce[16], dig[20];
    char key[32], accept[32], cat[96], *req = w->o, *end;
    uint32_t deadline;
    int k;
    size_t n;
    memset(w, 0, offsetof(oca_ws, r));
    w->p = p;
    w->fd = -1;
    deadline = plat_ms(p) + (uint32_t)timeout_ms;
    arc4random_buf(nonce, sizeof nonce);
    oca_b64(nonce, sizeof nonce, key);
    snprintf(cat, sizeof cat, "%s%s", key, GUID);
    oca_sha1((const unsigned char *)cat, strlen(cat), dig);
    oca_b64(dig, sizeof dig, accept);
    n = (size_t)snprintf(req, sizeof w->o,
                         "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                         "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n%s%s%s\r\n",
                         path_query, host, key, auth ? "Authorization: " : "", auth ? auth : "", auth ? "\r\n" : "");
    if (n >= sizeof w->o) { fail(w, "upgrade request too long"); return -1; }
    if ((w->fd = plat_connect(p, ip, port)) < 0) { fail(w, "no socket"); return -1; }
    k = wait_fd(w, 1, deadline);
    if (k < 0) { drop(w); return -2; }
    if (k == 0 || !plat_connected(p, w->fd)) { fail(w, k ? "connection refused" : "connect timed out"); drop(w); return -1; }
    if ((k = send_all(w, req, n, deadline)) < 0) { drop(w); return k; }
    for (;;) {                                  /* the answer's head, at most 4 KB */
        long got;
        if (w->rlen >= 4096) { fail(w, "upgrade answer head too long"); drop(w); return -1; }
        got = plat_recv(p, w->fd, w->r + w->rlen, 4096 - w->rlen);
        if (got > 0) {
            w->rlen += (size_t)got;
            w->r[w->rlen] = 0;
            if ((end = strstr(w->r, "\r\n\r\n")) != NULL) break;
            continue;
        }
        if (got == 0 || got != PLAT_AGAIN) { fail(w, "closed during the upgrade"); drop(w); return -1; }
        k = wait_fd(w, 0, deadline);
        if (k < 0) { drop(w); return -2; }
        if (k == 0) { fail(w, "upgrade timed out"); drop(w); return -1; }
    }
    end[2] = 0;                                 /* keep the last header's CRLF for the scan */
    if (sscanf(w->r, "HTTP/1.1 %d", &w->status) != 1) { fail(w, "not an HTTP answer"); drop(w); return -1; }
    if (w->status != 101) { snprintf(w->why, sizeof w->why, "upgrade refused: HTTP %d", w->status); drop(w); return -1; }
    if (!hdr_has(w->r, "Upgrade", "websocket", 1) || !hdr_has(w->r, "Connection", "upgrade", 1)) {
        fail(w, "101 without Upgrade: websocket"); drop(w); return -1;
    }
    if (!hdr_has(w->r, "Sec-WebSocket-Accept", accept, 0)) { fail(w, "wrong Sec-WebSocket-Accept"); drop(w); return -1; }
    if (hdr_has(w->r, "Sec-WebSocket-Extensions", "", 1)) { fail(w, "an extension we did not ask for"); drop(w); return -1; }
    n = (size_t)(end + 4 - w->r);               /* frames already received stay */
    memmove(w->r, w->r + n, w->rlen - n);
    w->rlen -= n;
    w->state = OCA_WS_OPEN;
    return 0;
}

int oca_ws_send_text(oca_ws *w, const char *s, size_t n, long timeout_ms)
{
    int k;
    if (w->state != OCA_WS_OPEN) return -1;
    if ((k = frame(w, 1, s, n, plat_ms(w->p) + (uint32_t)timeout_ms)) < 0) { drop(w); return -1; }
    return 0;
}

int oca_ws_fill(oca_ws *w)
{
    long got;
    if (w->fd < 0) return -1;
    if (w->rlen >= sizeof w->r) return 0;       /* oca_ws_next consumes first */
    got = plat_recv(w->p, w->fd, w->r + w->rlen, sizeof w->r - w->rlen);
    if (got > 0) { w->rlen += (size_t)got; return 0; }
    if (got == PLAT_AGAIN) return 0;
    fail(w, got == 0 ? "the peer closed the connection" : "receive failed");
    if (!w->close_code) w->close_code = 1006;
    drop(w);
    return -1;
}

/* Fails the connection with a close code. */
static int protocol(oca_ws *w, uint16_t code, const char *why)
{
    fail(w, why);
    oca_ws_close(w, code);
    w->close_code = code;
    return -1;
}

int oca_ws_next(oca_ws *w, const char **msg, size_t *len)
{
    for (;;) {
        unsigned char *b = (unsigned char *)w->r;
        size_t h = 2, i;
        uint64_t n;
        int fin, op;
        if (w->state == OCA_WS_CLOSED && w->rlen < 2) return -1;
        if (w->rlen < 2) return 0;
        fin = b[0] & 0x80;
        op = b[0] & 0x0F;
        if (b[0] & 0x70) return protocol(w, 1002, "RSV bits set");
        if (b[1] & 0x80) return protocol(w, 1002, "a masked frame from the server");
        n = b[1] & 0x7F;
        if (n == 126) { if (w->rlen < 4) return 0; n = (uint64_t)b[2] << 8 | b[3]; h = 4; }
        else if (n == 127) {
            if (w->rlen < 10) return 0;
            for (n = 0, i = 0; i < 8; i++) n = n << 8 | b[2 + i];
            h = 10;
        }
        if (op & 8) {
            if (!fin || n > 125) return protocol(w, 1002, "a fragmented or long control frame");
        } else if (n > OCA_WS_MAX) return protocol(w, 1009, "message too big");
        if (w->rlen < h + n) {
            if (w->state == OCA_WS_CLOSED) return -1;
            return 0;
        }
        {
            const char *pl = w->r + h;
            size_t pn = (size_t)n, used = h + (size_t)n;
            int done = 0;
            if (op == 8) {                      /* close: answer with the same code and stop */
                w->close_code = (uint16_t)(pn >= 2 ? ((unsigned)(unsigned char)pl[0] << 8 | (unsigned char)pl[1]) : 1005u);
                fail(w, "the peer closed");
                if (w->state == OCA_WS_OPEN) {
                    char c[2] = { (char)(w->close_code >> 8), (char)w->close_code };
                    frame(w, 8, c, pn >= 2 ? 2 : 0, plat_ms(w->p) + 1000);
                }
                w->rlen = 0;
                drop(w);
                return -1;
            }
            if (op == 9) {                      /* ping: pong with the same payload */
                char tmp[125];
                memcpy(tmp, pl, pn);
                memmove(w->r, w->r + used, w->rlen - used);
                w->rlen -= used;
                if (w->state == OCA_WS_OPEN && frame(w, 10, tmp, pn, plat_ms(w->p) + 5000) < 0) { drop(w); return -1; }
                continue;
            }
            if (op == 10) { memmove(w->r, w->r + used, w->rlen - used); w->rlen -= used; continue; }
            if (op == 1 || op == 2) {
                if (w->msg_op) return protocol(w, 1002, "a new message inside a fragmented one");
                w->msg_op = op;
                w->mlen = 0;
            } else if (op == 0) {
                if (!w->msg_op) return protocol(w, 1002, "a continuation without a message");
            } else return protocol(w, 1002, "an unknown opcode");
            if (w->mlen + pn > OCA_WS_MAX) return protocol(w, 1009, "message too big");
            memcpy(w->m + w->mlen, pl, pn);
            w->mlen += pn;
            memmove(w->r, w->r + used, w->rlen - used);
            w->rlen -= used;
            if (fin) {
                if (w->msg_op == 1 && !oca_utf8_ok(w->m, w->mlen)) return protocol(w, 1007, "invalid UTF-8 in a text message");
                w->m[w->mlen] = 0;
                w->msg_op = 0;
                done = 1;
            }
            if (done) { *msg = w->m; *len = w->mlen; return 1; }
        }
    }
}

void oca_ws_close(oca_ws *w, uint16_t code)
{
    uint32_t deadline;
    if (w->fd < 0) { w->state = OCA_WS_CLOSED; return; }
    if (w->state == OCA_WS_OPEN) {
        char c[2] = { (char)(code >> 8), (char)code };
        deadline = plat_ms(w->p) + 1000;
        w->state = OCA_WS_CLOSING;
        if (frame(w, 8, c, 2, deadline) == 0) {
            for (;;) {                          /* the peer's close or EOF, a second at most */
                long got;
                char tmp[256];
                if (wait_fd(w, 0, deadline) != 1) break;
                got = plat_recv(w->p, w->fd, tmp, sizeof tmp);
                if (got == 0 || (got < 0 && got != PLAT_AGAIN)) break;
            }
        }
    }
    drop(w);
}
