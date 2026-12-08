/* Bounded stdio framing. The binding owns handles and schedules I/O. */
#ifndef MCP_STDIO_H
#define MCP_STDIO_H
#include <stddef.h>

enum { MCP_STDIO_MORE, MCP_STDIO_LINE, MCP_STDIO_LIMIT, MCP_STDIO_BAD };

typedef struct {
    char *buf;
    size_t cap, len;
    int cr, state;
} mcp_stdio_rx;

void mcp_stdio_init(mcp_stdio_rx *rx, char *buf, size_t cap);
/* Stops at one LF/CRLF frame or a terminal framing error and reports bytes
 * consumed. The line borrows buf until the next feed. EOF is clean only
 * between lines (mcp_stdio_boundary). */
int mcp_stdio_feed(mcp_stdio_rx *rx, const char *bytes, size_t n, size_t *used);
int mcp_stdio_boundary(const mcp_stdio_rx *rx);
/* Frame a serialized JSON message in place. Replace formatting CR/LF with
 * spaces, reject physical line breaks in strings and append LF. */
size_t mcp_stdio_line(char *buf, size_t len, size_t cap);

#endif
