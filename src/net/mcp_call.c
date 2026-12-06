#include "mcp_call.h"
#ifdef MCP_CALL_DEBUG
#include <stdio.h>
#define __SOCKET_NOLIBBASE__
#define __BSDSOCKET_NOLIBBASE__
#include <proto/socket.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#endif

typedef struct { plat *p; int fd; } sock_t;
static long io_send(void *v, const char *b, size_t n) { sock_t *s = v; return plat_send(s->p, s->fd, b, n); }
static long io_recv(void *v, char *b, size_t n) { sock_t *s = v; return plat_recv(s->p, s->fd, b, n); }

int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms)
{
    return mcp_call_tls(p, ip, port, req, len, rx, timeout_ms, NULL);
}

int mcp_call_tls(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms,
                 const mcp_transport *tls)
{
    uint32_t start = plat_ms(p);
    size_t sent = 0;
    int up = 0, rc = MCP_CALL_OK, st = MCP_RX_MORE;
    int opened = 0, shaking = 0;           /* the transport's slot is open; its handshake not done */
    int fd = plat_connect(p, ip, port);
    sock_t sk;

    if (!plat_fd_ok(fd)) {
        if (fd >= 0) plat_close(p, fd);
        return MCP_CALL_CONNECT;
    }
    while (rc == MCP_CALL_OK && st == MCP_RX_MORE) {
        fd_set r, w;
        char buf[1024];
        long k, left = timeout_ms - (long)(plat_ms(p) - start);
        int bits;
        if (left <= 0) {
#ifdef MCP_CALL_DEBUG
            struct sockaddr_in me;
            socklen_t ml = sizeof me;
            struct Library *SocketBase = p->sockbase;
            LONG av = -1;
            getsockname(fd, (struct sockaddr *)&me, &ml);
            IoctlSocket(fd, FIONREAD, (char *)&av);
            printf("timeout: up %d sent %lu of %lu, port %u, readable %ld, recv now %ld, rx state %d len %lu\n", up, (unsigned long)sent, (unsigned long)len,
                   ntohs(me.sin_port), (long)av, plat_recv(p, fd, (char *)&me, 1), st, (unsigned long)rx->len);
#endif
            rc = MCP_CALL_TIMEOUT;
            break;
        }
        FD_ZERO(&r);
        FD_ZERO(&w);
        if (!up) FD_SET(fd, &w);                    /* the connect */
        else if (shaking) {                         /* the handshake: the direction it waits for */
            if (tls->wants_write(tls->ctx, 0) == 1) FD_SET(fd, &w);
            else FD_SET(fd, &r);
        } else {
            FD_SET(fd, &r);
            if (sent < len) FD_SET(fd, &w);
        }
        /* Bytes the transport already decoded are read without waiting on the socket. */
        bits = opened && !shaking && tls->pending && tls->pending(tls->ctx, 0) ? 0 : plat_select(p, fd + 1, &r, &w, left);
        if (bits & PLAT_BREAK) { rc = MCP_CALL_BREAK; break; }
        if (!up) {
            if (!FD_ISSET(fd, &w)) continue;
            if (!plat_connected(p, fd)) { rc = MCP_CALL_CONNECT; break; }
            up = 1;
            if (tls) {
                mcp_tio io;
                sk.p = p;
                sk.fd = fd;
                io.send = io_send;
                io.recv = io_recv;
                io.ctx = &sk;
                if (tls->open(tls->ctx, 0, &io) != 0) { rc = MCP_CALL_TLS; break; }
                opened = shaking = 1;
            } else
                continue;                           /* the request goes on the next turn */
        }
        if (shaking) {
            int h = tls->handshake(tls->ctx, 0);
            if (h == MCP_T_FAIL) { rc = MCP_CALL_TLS; break; }
            if (h == MCP_T_DONE) shaking = 0;
            continue;
        }
        if (sent < len && (FD_ISSET(fd, &w) || opened)) {
            k = opened ? tls->send(tls->ctx, 0, req + sent, len - sent) : plat_send(p, fd, req + sent, len - sent);
            if (k == PLAT_ERROR) { rc = MCP_CALL_SEND; break; }
            if (k > 0) sent += (size_t)k;
        }
        if (FD_ISSET(fd, &r) || (opened && tls->pending && tls->pending(tls->ctx, 0))) {
            k = opened ? tls->recv(tls->ctx, 0, buf, sizeof buf) : plat_recv(p, fd, buf, sizeof buf);
            if (k == PLAT_AGAIN) continue;
            if (k < 0) { rc = MCP_CALL_CLOSED; break; }
            st = mcp_rx_feed(rx, buf, (size_t)k);
            if (k == 0 && st == MCP_RX_BAD) rc = MCP_CALL_CLOSED;
        }
    }
    if (opened) {
        if (!shaking && rc == MCP_CALL_OK) tls->shutdown(tls->ctx, 0);   /* close_notify, tried once */
        tls->close(tls->ctx, 0);            /* its memory back to the instance's arena */
    }
    plat_close(p, fd);
    if (rc != MCP_CALL_OK) return rc;
    return st == MCP_RX_DONE ? MCP_CALL_OK : st == MCP_RX_LIMIT ? MCP_CALL_LIMIT : MCP_CALL_PROTOCOL;
}
