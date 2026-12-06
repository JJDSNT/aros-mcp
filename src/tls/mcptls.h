/* mcptls.library (ISSUE-0013 T3): TLS for mcp.library's endpoints, in a library of its own so that
 * an endpoint without TLS opens nothing of it and mcp.library carries no mbedTLS. Internal and
 * unstable like mcp.library: no public header, no stable vector, no version promise.
 *
 * It holds src/net/mcp_tls.c (several instances, per-instance arenas, mbedTLS's own mutexes on
 * SignalSemaphores) over the private mbedTLS, and depends on nothing in mcp.library: the transport
 * it returns gets a connection's socket only as send and receive functions from the loop
 * (mcp_tio). mcp.library opens it on demand, as it opens dnssd.library; never the reverse.
 *
 * Vectors (after Open, Close, Expunge, Null):
 *   5 TlsSize(conns D0, heap D1)                              bytes of the block for an instance
 *   6 TlsInit(mem A0, size D0, conns D1, heap D2, cert A1, key A2, out A3)
 *                                                             NULL and *out, or a static reason
 *   7 TlsTransport(t A0)                                      const mcp_transport *
 *   8 TlsFree(t A0)
 *   9 TlsQuery(t A0, what D0)                                 MCPTLS_Q_ below; t may be NULL for
 *                                                             the library-wide ones
 *  10 TlsClientInit(mem A0, size D0, heap D1, ca A1, out A2)  T4: a client; size TlsSize(1, heap).
 *                                                             The calling task uses it, alone,
 *                                                             until TlsFree
 *  11 TlsClientName(t A0, name A1)                            the server's name to verify; 0 or -1
 *  12 TlsClientWhy(t A0)                                      why the last handshake failed, or NULL
 * Expunge is refused while an instance exists. */
#ifndef MCPTLS_H
#define MCPTLS_H
#include <exec/types.h>
#include <aros/libcall.h>

#define MCPTLS_NAME "mcptls.library"

#define MCPTLS_Q_IN_USE      1      /* the instance's arena: bytes in use */
#define MCPTLS_Q_PEAK        2      /* its high mark */
#define MCPTLS_Q_REFUSED     3      /* allocations that did not fit */
#define MCPTLS_Q_INSTANCES   4      /* library-wide: instances alive */
#define MCPTLS_Q_GLOBAL_PEAK 5      /* library-wide: the global arena's high mark */
#define MCPTLS_Q_REVISION    6      /* library-wide */
#define MCPTLS_Q_FLAGS       7      /* a client's last verification flags (MBEDTLS_X509_BADCERT_*) */

#define TlsSize(base, conns, heap) \
    AROS_LC2(ULONG, TlsSize, AROS_LCA(LONG, (conns), D0), AROS_LCA(ULONG, (heap), D1), struct Library *, (base), 5, Mcptls)
#define TlsInit(base, mem, size, conns, heap, cert, key, out) \
    AROS_LC7(CONST_STRPTR, TlsInit, AROS_LCA(APTR, (mem), A0), AROS_LCA(ULONG, (size), D0), AROS_LCA(LONG, (conns), D1), \
             AROS_LCA(ULONG, (heap), D2), AROS_LCA(CONST_STRPTR, (cert), A1), AROS_LCA(CONST_STRPTR, (key), A2), \
             AROS_LCA(APTR *, (out), A3), struct Library *, (base), 6, Mcptls)
#define TlsTransport(base, t) \
    AROS_LC1(APTR, TlsTransport, AROS_LCA(APTR, (t), A0), struct Library *, (base), 7, Mcptls)
#define TlsFree(base, t) \
    AROS_LC1(void, TlsFree, AROS_LCA(APTR, (t), A0), struct Library *, (base), 8, Mcptls)
#define TlsQuery(base, t, what) \
    AROS_LC2(IPTR, TlsQuery, AROS_LCA(APTR, (t), A0), AROS_LCA(ULONG, (what), D0), struct Library *, (base), 9, Mcptls)
#define TlsClientInit(base, mem, size, heap, ca, out) \
    AROS_LC5(CONST_STRPTR, TlsClientInit, AROS_LCA(APTR, (mem), A0), AROS_LCA(ULONG, (size), D0), AROS_LCA(ULONG, (heap), D1), \
             AROS_LCA(CONST_STRPTR, (ca), A1), AROS_LCA(APTR *, (out), A2), struct Library *, (base), 10, Mcptls)
#define TlsClientName(base, t, name) \
    AROS_LC2(LONG, TlsClientName, AROS_LCA(APTR, (t), A0), AROS_LCA(CONST_STRPTR, (name), A1), struct Library *, (base), 11, Mcptls)
#define TlsClientWhy(base, t) \
    AROS_LC1(CONST_STRPTR, TlsClientWhy, AROS_LCA(APTR, (t), A0), struct Library *, (base), 12, Mcptls)
#endif
