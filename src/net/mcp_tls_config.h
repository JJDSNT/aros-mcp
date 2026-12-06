/* mbedTLS configuration of an MCP endpoint (ISSUE-0013): the AROS port's own configuration,
 * unchanged, and switches on top of it.
 *   MBEDTLS_SSL_SRV_C       the server handshake; off in the AROS tree (upstream candidate U1),
 *                           so this build is private until that is decided upstream.
 *   MBEDTLS_THREADING_C,    mbedTLS's own protection of its global state (PSA's key slots, data
 *   MBEDTLS_THREADING_ALT   and RNG) with mutexes given by mcp_tls.c: several endpoints at once
 *                           (T2). The memory goes to per-endpoint arenas through
 *                           MBEDTLS_PLATFORM_MEMORY (already in the port's configuration).
 * MCP_TLS_HOST: the same sources on the Linux host for the host tests, with the platform's entropy
 * (getrandom) and clock instead of entropy.resource and the AROS hooks. */
#include "mbedtls_aros_config.h"
#define MBEDTLS_SSL_SRV_C
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_ALT
#undef MBEDTLS_PSA_KEY_STORE_DYNAMIC        /* a fixed table: no global slices in an endpoint's arena */
#ifdef MCP_TLS_HOST
#undef MBEDTLS_NO_PLATFORM_ENTROPY
#undef MBEDTLS_ENTROPY_HARDWARE_ALT
#undef MBEDTLS_PLATFORM_MS_TIME_ALT
#undef MBEDTLS_NET_ALT
#undef MBEDTLS_NET_C
#endif
