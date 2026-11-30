#include "mcp_call.h"
#ifdef MCP_CALL_DEBUG
#include <stdio.h>
#define __SOCKET_NOLIBBASE__
#define __BSDSOCKET_NOLIBBASE__
#include <proto/socket.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#endif

int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms)
{
    uint32_t start = plat_ms(p);
    size_t sent = 0;
    int up = 0, rc = MCP_CALL_OK, st = MCP_RX_MORE;
    int fd = plat_connect(p, ip, port);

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
        if (up) FD_SET(fd, &r);
        if (sent < len) FD_SET(fd, &w);
        bits = plat_select(p, fd + 1, &r, &w, left);
        if (bits & PLAT_BREAK) { rc = MCP_CALL_BREAK; break; }
        if (FD_ISSET(fd, &w)) {
            if (!up && !plat_connected(p, fd)) { rc = MCP_CALL_CONNECT; break; }
            up = 1;
            k = plat_send(p, fd, req + sent, len - sent);
            if (k == PLAT_ERROR) { rc = MCP_CALL_SEND; break; }
            if (k > 0) sent += (size_t)k;
        }
        if (FD_ISSET(fd, &r)) {
            k = plat_recv(p, fd, buf, sizeof buf);
            if (k == PLAT_AGAIN) continue;
            if (k < 0) { rc = MCP_CALL_CLOSED; break; }
            st = mcp_rx_feed(rx, buf, (size_t)k);
            if (k == 0 && st == MCP_RX_BAD) rc = MCP_CALL_CLOSED;
        }
    }
    plat_close(p, fd);
    if (rc != MCP_CALL_OK) return rc;
    return st == MCP_RX_DONE ? MCP_CALL_OK : st == MCP_RX_LIMIT ? MCP_CALL_LIMIT : MCP_CALL_PROTOCOL;
}
