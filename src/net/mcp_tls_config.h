/* mbedTLS configuration of an MCP endpoint (ISSUE-0013): the AROS port's own configuration,
 * unchanged, and two switches on top of it.
 *   MBEDTLS_SSL_SRV_C              the server handshake; off in the AROS tree (upstream candidate U1),
 *                                  so this build is private until that is decided upstream.
 *   MBEDTLS_MEMORY_BUFFER_ALLOC_C  mbedTLS allocates from one pool given at start: a connection that
 *                                  does not fit fails its handshake; nothing grows (AGENTS.md).
 * MCP_TLS_HOST: the same sources on the Linux host for the host tests, with the platform's entropy
 * (getrandom) and clock instead of entropy.resource and the AROS hooks. */
#include "mbedtls_aros_config.h"
#define MBEDTLS_SSL_SRV_C
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C
#ifdef MCP_TLS_MEASURE
#define MBEDTLS_MEMORY_DEBUG        /* measurement builds: the pool's high mark */
#endif
#ifdef MCP_TLS_HOST
#undef MBEDTLS_NO_PLATFORM_ENTROPY
#undef MBEDTLS_ENTROPY_HARDWARE_ALT
#undef MBEDTLS_PLATFORM_MS_TIME_ALT
#undef MBEDTLS_NET_ALT
#undef MBEDTLS_NET_C
#define MBEDTLS_MEMORY_DEBUG        /* the pool's high mark, for the measurements */
#endif
