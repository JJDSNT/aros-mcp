/* Staged start-up probe for m68k benches (docs/test-benches.md, "m68k: staged runs"). One source,
 * three programs, so that each layer is isolated before a full integration runs:
 *   st_crt   no extra libraries: loading a small binary, the C runtime, mcp.library
 *   st_ssl   + OpenSSL: loading a ~3 MB binary, RAND_bytes (getentropy underneath)
 *   st_curl  + libcurl over OpenSSL: RAND_bytes, then curl_global_init, curl_version
 *   st_curl0 the same without RAND_bytes first: whether curl's init depends on it
 * Every step writes SYS:out/stage.NAME-STEP at once (the host sees it live) and prints the step
 * with milliseconds since main. A step that never returns leaves its "-begin" marker as the last. */
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#ifdef ST_SSL
#include <openssl/rand.h>
#include <openssl/err.h>
#endif
#ifdef ST_CURL
#include <curl/curl.h>
#endif

#ifndef ST_NAME
#define ST_NAME "crt"
#endif
static struct timeval t0;

static void mark(const char *step, const char *detail)
{
    struct timeval t;
    char path[96];
    FILE *f;
    long ms;
    gettimeofday(&t, NULL);
    ms = (t.tv_sec - t0.tv_sec) * 1000L + (t.tv_usec - t0.tv_usec) / 1000L;
    snprintf(path, sizeof path, "SYS:out/stage." ST_NAME "-%s", step);
    if ((f = fopen(path, "w"))) { fprintf(f, "%ld ms %s\n", ms, detail ? detail : ""); fclose(f); }
    printf("%6ld ms  " ST_NAME " %s %s\n", ms, step, detail ? detail : "");
    fflush(stdout);
}

int main(void)
{
    struct Library *b;
    gettimeofday(&t0, NULL);
    mark("main", "reached main()");
    b = OpenLibrary("mcp.library", 0);
    mark("mcplib", b ? "mcp.library open" : "mcp.library missing");
    if (b) CloseLibrary(b);
#ifdef ST_SSL
    {
        unsigned char r[16];
        char d[160];
        int rc;
        mark("rand-begin", NULL);
        rc = RAND_bytes(r, sizeof r);
        snprintf(d, sizeof d, "rc %d %s", rc, rc == 1 ? "" : (ERR_reason_error_string(ERR_peek_error()) ? ERR_reason_error_string(ERR_peek_error()) : "?"));
        mark("rand", d);
    }
#endif
#ifdef ST_CURL
    {
        char d[160];
        mark("curl-begin", NULL);
        snprintf(d, sizeof d, "rc %d", (int)curl_global_init(CURL_GLOBAL_DEFAULT));
        mark("curl-init", d);
        snprintf(d, sizeof d, "%.150s", curl_version());
        mark("curl-version", d);
        curl_global_cleanup();
    }
#endif
    mark("end", NULL);
    return 0;
}
