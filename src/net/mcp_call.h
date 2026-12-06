/* One blocking client call on the plat layer. */
#ifndef MCP_CALL_H
#define MCP_CALL_H
#include "plat.h"
#include "../core/mcp_client.h"

#include "mcp_loop.h"

enum { MCP_CALL_OK, MCP_CALL_CONNECT, MCP_CALL_SEND, MCP_CALL_TIMEOUT, MCP_CALL_BREAK,
       MCP_CALL_CLOSED, MCP_CALL_PROTOCOL, MCP_CALL_LIMIT, MCP_CALL_TLS };

/* Sends req, reads into rx (already initialised). Closing the socket is the
 * cancellation signal, so every early return also cancels on the server. */
int mcp_call(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms);
/* The same over a client transport (ISSUE-0013 T4: mcp_tls_client's), slot 0, or plain when tls
 * is NULL. timeout_ms bounds everything from the connect on: the handshake included, as one
 * absolute deadline. plat_stop (another task's cancel) ends it during the handshake as at any
 * other step, except while a step of the handshake computes. MCP_CALL_TLS: the handshake failed
 * (the transport says why: mcp_tls_client_why); nothing of the request was sent. */
int mcp_call_tls(plat *p, uint32_t ip, uint16_t port, const char *req, size_t len, mcp_rx *rx, long timeout_ms,
                 const mcp_transport *tls);
#endif
