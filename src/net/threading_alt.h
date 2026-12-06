/* mbedTLS's mutex type for MBEDTLS_THREADING_ALT (ISSUE-0013 T2): a SignalSemaphore on AROS, a
 * pthread mutex on the host. The functions are given by mcp_tls.c (mbedtls_threading_set_alt). */
#ifndef MCP_THREADING_ALT_H
#define MCP_THREADING_ALT_H
#ifdef __AROS__
#include <exec/semaphores.h>
typedef struct { struct SignalSemaphore s; int ok; } mbedtls_threading_mutex_t;
#else
#include <pthread.h>
typedef struct { pthread_mutex_t m; int ok; } mbedtls_threading_mutex_t;
#endif
#endif
