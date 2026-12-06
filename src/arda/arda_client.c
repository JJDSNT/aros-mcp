#define __BSDSOCKET_NOLIBBASE__
#define __SOCKET_NOLIBBASE__
#include "arda_client.h"
#include <exec/libraries.h>
#include <proto/exec.h>
#include <proto/socket.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <errno.h>
#include <string.h>

#define BASE struct Library *SocketBase = c->sockbase

/* Waits for fd to be readable or writable, the deadline or the abort signals. 1 ready, 0 time, -1 aborted. */
static int wait_fd(arda_conn *c, int writing, ULONG abort, LONG ms)
{
    BASE;
    fd_set r, w;
    struct timeval tv;
    ULONG sigs = abort;
    LONG n;
    if (ms <= 0) return 0;
    FD_ZERO(&r); FD_ZERO(&w);
    FD_SET(c->fd, writing ? &w : &r);
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    n = WaitSelect(c->fd + 1, &r, &w, NULL, &tv, abort ? &sigs : NULL);
    if (abort && (sigs & abort)) return -1;
    return n > 0 ? 1 : 0;
}

int arda_connect(arda_conn *c, ULONG ip, UWORD port, ULONG abort, LONG timeout_ms)
{
    struct sockaddr_in a;
    LONG one = 1, e = 0;
    socklen_t el = sizeof e;
    int r;
    c->fd = -1;
    if (!(c->sockbase = OpenLibrary("bsdsocket.library", 4))) return ARDA_C_NONET;
    {
        BASE;
        if ((c->fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return ARDA_C_NONET;
        IoctlSocket(c->fd, FIONBIO, (char *)&one);
        memset(&a, 0, sizeof a);
        a.sin_len = sizeof a;
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(ip);
        a.sin_port = htons(port);
        if (connect(c->fd, (struct sockaddr *)&a, sizeof a) == 0) return ARDA_C_OK;
        if (Errno() != EINPROGRESS) return ARDA_C_CONNECT;
        if ((r = wait_fd(c, 1, abort, timeout_ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &e, &el) || e) return ARDA_C_CONNECT;
    }
    return ARDA_C_OK;
}

int arda_command(arda_conn *c, const char *line, arda_rx *rx, ULONG abort, LONG timeout_ms)
{
    BASE;
    char req[ARDA_MAX_LINE + 2], in[512];
    size_t n, sent = 0;
    LONG k;
    int r, st = ARDA_MORE;
    if (!arda_request_ok(line)) return ARDA_C_BADLINE;          /* nothing is sent */
    if (c->fd < 0) return ARDA_C_CLOSED;
    n = strlen(line);
    memcpy(req, line, n);
    req[n++] = '\n';
    while (sent < n) {
        if ((r = wait_fd(c, 1, abort, timeout_ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        k = send(c->fd, req + sent, n - sent, 0);
        if (k < 0 && Errno() != EAGAIN && Errno() != EWOULDBLOCK) return ARDA_C_CLOSED;
        if (k > 0) sent += (size_t)k;
    }
    while (st == ARDA_MORE) {
        if ((r = wait_fd(c, 0, abort, timeout_ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        k = recv(c->fd, in, sizeof in, 0);
        if (k < 0) { if (Errno() == EAGAIN || Errno() == EWOULDBLOCK) continue; return ARDA_C_CLOSED; }
        st = arda_rx_feed(rx, in, (size_t)k);
        if (k == 0 && st != ARDA_DONE) return ARDA_C_CLOSED;
    }
    return st == ARDA_DONE ? ARDA_C_OK : st == ARDA_LIMIT ? ARDA_C_LIMIT : ARDA_C_PROTOCOL;
}

static int send_all(arda_conn *c, const char *p, size_t n, ULONG abort, LONG ms)
{
    BASE;
    size_t sent = 0;
    LONG k;
    int r;
    while (sent < n) {
        if ((r = wait_fd(c, 1, abort, ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        k = send(c->fd, (APTR)(p + sent), n - sent, 0);
        if (k < 0 && Errno() != EAGAIN && Errno() != EWOULDBLOCK) return ARDA_C_CLOSED;
        if (k > 0) sent += (size_t)k;
    }
    return ARDA_C_OK;
}

/* Reads one response line into rx, a byte at a time, so that nothing beyond it is taken. */
static int read_line(arda_conn *c, arda_rx *rx, ULONG abort, LONG ms)
{
    BASE;
    char ch;
    LONG k;
    int r, st = ARDA_MORE;
    while (st == ARDA_MORE) {
        if ((r = wait_fd(c, 0, abort, ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        k = recv(c->fd, &ch, 1, 0);
        if (k < 0) { if (Errno() == EAGAIN || Errno() == EWOULDBLOCK) continue; return ARDA_C_CLOSED; }
        if (k == 0) return ARDA_C_CLOSED;
        st = arda_rx_feed(rx, &ch, 1);
    }
    return st == ARDA_DONE ? ARDA_C_OK : st == ARDA_LIMIT ? ARDA_C_LIMIT : ARDA_C_PROTOCOL;
}

int arda_get(arda_conn *c, const char *path, char *out, size_t cap, size_t *n, arda_rx *rx, ULONG abort, LONG timeout_ms)
{
    BASE;
    char line[ARDA_MAX_LINE + 2];
    size_t size = 0, got = 0;
    const char *t;
    int rc;
    LONG k;
    *n = 0;
    if (strlen(path) + 4 > ARDA_MAX_LINE) return ARDA_C_BADLINE;
    strcpy(line, "GET ");
    strcat(line, path);
    if (!arda_request_ok(line)) return ARDA_C_BADLINE;
    strcat(line, "\n");
    if ((rc = send_all(c, line, strlen(line), abort, timeout_ms)) != ARDA_C_OK) return rc;
    if ((rc = read_line(c, rx, abort, timeout_ms)) != ARDA_C_OK) return rc;
    if (rx->kind == ARDA_ERR) return ARDA_C_OK;
    t = arda_rx_text(rx);
    if (rx->kind != ARDA_OK_LINE || strncmp(t, "SIZE ", 5)) return ARDA_C_PROTOCOL;
    for (t += 5; *t >= '0' && *t <= '9'; t++) size = size * 10 + (size_t)(*t - '0');
    if (*t) return ARDA_C_PROTOCOL;
    if (size > cap) return ARDA_C_LIMIT;                       /* the stream is lost: close */
    while (got < size) {
        int r;
        if ((r = wait_fd(c, 0, abort, timeout_ms)) <= 0) return r < 0 ? ARDA_C_ABORTED : ARDA_C_TIMEOUT;
        k = recv(c->fd, out + got, size - got, 0);
        if (k < 0) { if (Errno() == EAGAIN || Errno() == EWOULDBLOCK) continue; return ARDA_C_CLOSED; }
        if (k == 0) return ARDA_C_CLOSED;
        got += (size_t)k;
    }
    *n = size;
    return ARDA_C_OK;
}

int arda_put(arda_conn *c, const char *path, const char *data, size_t n, arda_rx *rx, ULONG abort, LONG timeout_ms)
{
    char line[ARDA_MAX_LINE + 2], num[12];
    size_t i = sizeof num - 1, v = n;
    int rc;
    num[i] = 0;
    do num[--i] = (char)('0' + v % 10); while ((v /= 10) && i);
    if (strlen(path) + strlen(num + i) + 6 > ARDA_MAX_LINE) return ARDA_C_BADLINE;
    strcpy(line, "PUT ");
    strcat(line, path);
    strcat(line, " ");
    strcat(line, num + i);
    if (!arda_request_ok(line)) return ARDA_C_BADLINE;
    strcat(line, "\n");
    if ((rc = send_all(c, line, strlen(line), abort, timeout_ms)) != ARDA_C_OK) return rc;
    if ((rc = read_line(c, rx, abort, timeout_ms)) != ARDA_C_OK) return rc;
    if (rx->kind == ARDA_ERR) return ARDA_C_OK;
    if (n == 0) return ARDA_C_OK;                              /* "OK WROTE 0", nothing more */
    if (rx->kind != ARDA_OK_LINE || strcmp(arda_rx_text(rx), "READY")) return ARDA_C_PROTOCOL;
    if ((rc = send_all(c, data, n, abort, timeout_ms)) != ARDA_C_OK) return rc;
    arda_rx_init(rx, rx->buf, rx->cap);
    return read_line(c, rx, abort, timeout_ms);
}

void arda_close(arda_conn *c)
{
    if (c->sockbase) {
        BASE;
        if (c->fd >= 0) CloseSocket(c->fd);
        CloseLibrary(c->sockbase);
    }
    c->sockbase = NULL;
    c->fd = -1;
}
