/* TLS for an MCP endpoint (ISSUE-0013): an mcp_transport over mbedTLS, built with
 * mcp_tls_config.h (the AROS port's configuration plus the server handshake and a fixed pool).
 *
 * Contract:
 * - Memory: everything mbedTLS takes comes from the block given to mcp_tls_init, sized by
 *   mcp_tls_size(conns, heap). A handshake that does not fit fails and the connection is dropped;
 *   nothing is allocated from the system.
 * - Tasks: mbedTLS here is built without threads (as in the AROS tree) and keeps global state (its
 *   pool, PSA). One TLS context per program (per library) at a time; init refuses a second one.
 *   Every call after init is made from the loop's own task.
 * - Entropy: the system's (entropy.resource through the port's hook; getrandom on the host). With
 *   none, init fails and says so: never a weak fallback.
 * - Versions: TLS 1.2 and 1.3; nothing older. The certificate and key are the operator's (PEM);
 *   no key is made here. */
#ifndef MCP_TLS_H
#define MCP_TLS_H
#include "mcp_loop.h"

typedef struct mcp_tls mcp_tls;

/* heap: bytes of mbedTLS pool per connection; 0: the default (MCP_TLS_HEAP). */
#define MCP_TLS_HEAP 65536
#define MCP_TLS_BASE 49152          /* the certificate, key, configuration and PSA's state */
size_t mcp_tls_size(int conns, size_t heap);
/* PEM texts, NUL-terminated (mbedTLS's PEM parser wants the NUL counted in the length, done here).
 * NULL and *out, or a static reason. */
const char *mcp_tls_init(void *mem, size_t size, int conns, size_t heap,
                         const char *cert_pem, const char *key_pem, mcp_tls **out);
const mcp_transport *mcp_tls_transport(mcp_tls *t);
/* Frees what mbedTLS holds and lets another context be made. All connections closed first. */
void mcp_tls_free(mcp_tls *t);
/* The pool's high mark (a build with MBEDTLS_MEMORY_DEBUG; else 0), for measurements. */
size_t mcp_tls_peak(mcp_tls *t);
/* Bytes of the pool in use now (the same builds): after init, the base; it must come back to it
 * once every connection is closed, failed handshakes included. */
size_t mcp_tls_in_use(mcp_tls *t);

#endif
