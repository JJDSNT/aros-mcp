/* One blocking client call on the plat layer. */
#ifndef MCP_CALL_H
#define MCP_CALL_H
#include "plat.h"
#include "../core/mcp_client.h"

enum { MCP_CALL_OK, MCP_CALL_CONNECT, MCP_CALL_SEND, MCP_CALL_TIMEOUT, MCP_CALL_BREAK,
       MCP_CALL_CLOSED, MCP_CALL_PROTOCOL, MCP_CALL_LIMIT };

/* Sends req, reads into rx (already initialised). Closing the socket is the
 * cancellation signal, so every early return also cancels on the server. */
int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms);
#endif
