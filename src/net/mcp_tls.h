/* TLS for an MCP endpoint (ISSUE-0013): an mcp_transport over mbedTLS, built with
 * mcp_tls_config.h (the AROS port's configuration plus the server handshake and mbedTLS's own
 * threading support, with mutexes given here).
 *
 * Contract:
 * - Several instances at once, in one program or one library (T2): each endpoint has its own.
 * - Memory: what mbedTLS allocates for an instance comes from that instance's arena, inside the
 *   block given to mcp_tls_init and sized by mcp_tls_size(conns, heap). The arena is chosen by the
 *   calling task (the tasks attached to the instance); a block is given back to the arena that
 *   holds it, whatever task frees it. Instances cannot exhaust each other; a handshake that does
 *   not fit fails and open connections go on. What mbedTLS keeps globally (PSA) comes from a small
 *   fixed global arena. Nothing is allocated from the system.
 * - Tasks: every call for one instance is made by one task at a time (the loop's, which owns the
 *   sockets, attached while it runs; the creating task during init). A task is attached to one
 *   instance at most, so the arena charged is never ambiguous. An instance's blocks are freed by
 *   its attached task, or after that task has stopped using it (its arena takes no lock). mbedTLS's global state (PSA, its lazily built tables)
 *   is protected by its own mutexes (MBEDTLS_THREADING_ALT, given here: pthread on the host,
 *   SignalSemaphores on AROS). Plain endpoints never take them.
 * - Entropy: the system's (entropy.resource through the port's hook; getrandom on the host).
 *   With none, init fails and says so: never a weak fallback.
 * - Versions: TLS 1.2 and 1.3; nothing older. The certificate and key are the operator's (PEM);
 *   no key is made here. */
#ifndef MCP_TLS_H
#define MCP_TLS_H
#include "mcp_loop.h"
#include <stdint.h>

typedef struct mcp_tls mcp_tls;

/* heap: bytes of arena per connection; 0: the default (MCP_TLS_HEAP). */
#define MCP_TLS_HEAP 65536
#define MCP_TLS_BASE 49152          /* the certificate, key and configuration */
#define MCP_TLS_GLOBAL 4096         /* the global arena (PSA's own state: 256 bytes measured on the host), once per program */
size_t mcp_tls_size(int conns, size_t heap);
/* PEM texts, NUL-terminated. The calling task is attached for the call only, and must not be
 * attached to another instance (a running loop's task cannot make one). NULL and *out, or a
 * static reason. */
const char *mcp_tls_init(void *mem, size_t size, int conns, size_t heap,
                         const char *cert_pem, const char *key_pem, mcp_tls **out);
const mcp_transport *mcp_tls_transport(mcp_tls *t);
/* Frees what mbedTLS holds for this instance; the last one frees the global state too. All its
 * connections closed first; no attached task may still be using it. */
void mcp_tls_free(mcp_tls *t);
/* The arena: bytes in use, high mark, refusals. In use goes back to its value after init once
 * every connection is closed, failed handshakes included. */
size_t mcp_tls_in_use(mcp_tls *t);
size_t mcp_tls_peak(mcp_tls *t);
unsigned long mcp_tls_refused(mcp_tls *t);
/* Allocations served by the arena and free blocks visited, for measurements. */
void mcp_tls_counts(mcp_tls *t, unsigned long *allocs, unsigned long *steps);
/* ---- T4: a client ----
 * One connection (slot 0). The server's certificate is verified against ca_pem (one or more PEM
 * certificates: the trusted authorities, or the server's own self-signed certificate), and the
 * name given by mcp_tls_client_name against its subjectAltName (DNS name or IP address); there is
 * no mode without verification, and no connection without a name. The task that makes the client
 * stays attached to it until mcp_tls_free: it alone uses it (the task running the call). Size:
 * mcp_tls_size(1, heap). */
const char *mcp_tls_client_init(void *mem, size_t size, size_t heap, const char *ca_pem, mcp_tls **out);
/* The name for the next connection, at most 255 bytes; -1 if refused. */
int mcp_tls_client_name(mcp_tls *t, const char *name);
/* After a failed handshake: mbedTLS's verification flags (MBEDTLS_X509_BADCERT_*), and a static
 * reason (the name, the authority, the dates), or NULL if nothing failed. */
uint32_t mcp_tls_client_flags(mcp_tls *t);
const char *mcp_tls_client_why(mcp_tls *t);

/* Instances alive, and the global arena's high mark, for tests. */
int mcp_tls_instances(void);
size_t mcp_tls_global_peak(void);

#endif
