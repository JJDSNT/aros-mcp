#include "mcp_call.h"

int mcp_call(uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms)
{
    uint32_t start = plat_ms();
    size_t sent = 0;
    int up = 0, rc = MCP_CALL_OK, st = MCP_RX_MORE;
    int fd = plat_connect(ip, port);

    if (!plat_fd_ok(fd)) {
        if (fd >= 0) plat_close(fd);
        return MCP_CALL_CONNECT;
    }
    while (rc == MCP_CALL_OK && st == MCP_RX_MORE) {
        fd_set r, w;
        char buf[1024];
        long k, left = timeout_ms - (long)(plat_ms() - start);
        int bits;
        if (left <= 0) { rc = MCP_CALL_TIMEOUT; break; }
        FD_ZERO(&r);
        FD_ZERO(&w);
        if (up) FD_SET(fd, &r);
        if (sent < len) FD_SET(fd, &w);
        bits = plat_select(fd + 1, &r, &w, left);
        if (bits & PLAT_BREAK) { rc = MCP_CALL_BREAK; break; }
        if (FD_ISSET(fd, &w)) {
            if (!up && !plat_connected(fd)) { rc = MCP_CALL_CONNECT; break; }
            up = 1;
            k = plat_send(fd, req + sent, len - sent);
            if (k == PLAT_ERROR) { rc = MCP_CALL_SEND; break; }
            if (k > 0) sent += (size_t)k;
        }
        if (FD_ISSET(fd, &r)) {
            k = plat_recv(fd, buf, sizeof buf);
            if (k == PLAT_AGAIN) continue;
            if (k < 0) { rc = MCP_CALL_CLOSED; break; }
            st = mcp_rx_feed(rx, buf, (size_t)k);
            if (k == 0 && st == MCP_RX_BAD) rc = MCP_CALL_CLOSED;
        }
    }
    plat_close(fd);
    if (rc != MCP_CALL_OK) return rc;
    return st == MCP_RX_DONE ? MCP_CALL_OK : st == MCP_RX_LIMIT ? MCP_CALL_LIMIT : MCP_CALL_PROTOCOL;
}
