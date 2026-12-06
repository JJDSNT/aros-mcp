/* ocinit - O5.1 m68k diagnosis: each step of what mcpattach does before its first log line, printed
 * and flushed, so that a hang or a crash shows where. mcp.library, libcurl's global init (OpenSSL
 * underneath), OpenSSL's RAND_bytes (getentropy), and the libcurl version. */
#include <proto/exec.h>
#include <stdio.h>
#include <curl/curl.h>
#include <openssl/rand.h>
#include <openssl/err.h>

int main(void)
{
    struct Library *b;
    unsigned char r[16];
    int rc;
    printf("start\n"); fflush(stdout);
    b = OpenLibrary("mcp.library", 0);
    printf("mcp.library %s\n", b ? "open" : "missing"); fflush(stdout);
    if (b) CloseLibrary(b);
    printf("RAND_bytes...\n"); fflush(stdout);
    rc = RAND_bytes(r, sizeof r);
    printf("RAND_bytes rc %d err %lu %s\n", rc, ERR_peek_error(), ERR_reason_error_string(ERR_peek_error()) ? ERR_reason_error_string(ERR_peek_error()) : "-"); fflush(stdout);
    printf("curl_global_init...\n"); fflush(stdout);
    rc = curl_global_init(CURL_GLOBAL_DEFAULT);
    printf("curl_global_init rc %d\n", rc); fflush(stdout);
    printf("%s\n", curl_version()); fflush(stdout);
    curl_global_cleanup();
    printf("end\n");
    return 0;
}
