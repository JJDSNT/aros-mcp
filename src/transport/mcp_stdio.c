#include "mcp_stdio.h"

void mcp_stdio_init(mcp_stdio_rx *rx, char *buf, size_t cap)
{
    rx->buf = buf;
    rx->cap = cap;
    rx->len = 0;
    rx->cr = 0;
    rx->state = MCP_STDIO_MORE;
}

int mcp_stdio_feed(mcp_stdio_rx *rx, const char *bytes, size_t n, size_t *used)
{
    size_t i;
    if (rx->state == MCP_STDIO_LINE) mcp_stdio_init(rx, rx->buf, rx->cap);
    for (i = 0; i < n && rx->state == MCP_STDIO_MORE; i++) {
        char c = bytes[i];
        if (c == '\n') rx->state = MCP_STDIO_LINE;
        else if (rx->cr) rx->state = MCP_STDIO_BAD;
        else if (c == '\r') rx->cr = 1;
        else if (rx->len == rx->cap) rx->state = MCP_STDIO_LIMIT;
        else rx->buf[rx->len++] = c;
    }
    *used = i;
    return rx->state;
}

int mcp_stdio_boundary(const mcp_stdio_rx *rx)
{
    return rx->state == MCP_STDIO_LINE || (rx->state == MCP_STDIO_MORE && !rx->cr && !rx->len);
}

size_t mcp_stdio_line(char *buf, size_t len, size_t cap)
{
    size_t i;
    int quoted = 0, escape = 0;
    if (!len || len >= cap) return 0;
    for (i = 0; i < len; i++) {
        char c = buf[i];
        if (c == '\r' || c == '\n') {
            if (quoted) return 0;
            buf[i] = ' ';
        } else if (escape) escape = 0;
        else if (quoted && c == '\\') escape = 1;
        else if (c == '"') quoted = !quoted;
    }
    if (quoted) return 0;
    buf[len] = '\n';
    return len + 1;
}
