/* tls_client CAFILE NAME PORT TIMEOUT_MS [CANCEL_MS] [ROUNDS] - ISSUE-0013 T4: one client instance,
 * ROUNDS tools/list calls to 127.0.0.1:PORT over TLS, verifying NAME against the server's
 * certificate with CAFILE as the trusted authority. CANCEL_MS > 0: another thread cancels each call
 * (plat_stop) after that time. Prints one line a round:
 *   rc=N answer=0|1 elapsed=MS why=... in_use=BYTES base=BYTES
 * and exits 0 when the arena was back to its base after every round. */
#include "../../src/net/mcp_call.h"
#include "../../src/net/mcp_tls.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static plat P;
static long cancel_ms;
static volatile int done;

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
    b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

static void *canceller(void *v)
{
    long waited = 0;
    (void)v;
    while (!done && waited < cancel_ms) { usleep(10000); waited += 10; }
    if (!done) plat_stop(&P);
    return NULL;
}

int main(int argc, char **argv)
{
    static char req[4096], ans[65536];
    static mcp_node nodes[1024];
    char host[64];
    mcp_peer peer = { "tls_client", "0", host, "/mcp" , 0, NULL, NULL, NULL };
    mcp_tls *t;
    void *mem;
    size_t size, base, n;
    const char *why;
    char *ca;
    int port, rounds, k, bad = 0;
    long timeout;
    if (argc < 5) return 2;
    ca = slurp(argv[1]);
    port = atoi(argv[3]);
    timeout = atol(argv[4]);
    cancel_ms = argc > 5 ? atol(argv[5]) : 0;
    rounds = argc > 6 ? atoi(argv[6]) : 1;
    signal(SIGPIPE, SIG_IGN);
    size = mcp_tls_size(1, 0);
    mem = malloc(size);
    if ((why = mcp_tls_client_init(mem, size, 0, ca, &t)) != NULL) { printf("init: %s\n", why); return 1; }
    if (mcp_tls_client_name(t, argv[2])) { printf("name refused\n"); return 1; }
    base = mcp_tls_in_use(t);
    snprintf(host, sizeof host, "%s:%d", argv[2], port);
    n = mcp_client_list(&peer, 1, NULL, -1, req, sizeof req);
    for (k = 0; k < rounds; k++) {
        mcp_rx rx;
        mcp_doc d;
        pthread_t th;
        uint32_t t0;
        int rc, node, answer;
        if (!plat_init(&P)) { printf("plat\n"); return 1; }
        done = 0;
        if (cancel_ms > 0) pthread_create(&th, NULL, canceller, NULL);
        mcp_rx_init(&rx, 1, ans, sizeof ans, nodes, 1024);
        t0 = plat_ms(&P);
        rc = mcp_call_tls(&P, 0x7F000001u, (uint16_t)port, req, n, &rx, timeout, mcp_tls_transport(t));
        answer = rc == MCP_CALL_OK && mcp_rx_answer(&rx, &d, &node) == MCP_C_RESULT;
        done = 1;
        if (cancel_ms > 0) pthread_join(th, NULL);
        printf("rc=%d answer=%d elapsed=%lu why=%s flags=%lx in_use=%lu base=%lu\n", rc, answer,
               (unsigned long)(plat_ms(&P) - t0), rc == MCP_CALL_TLS && mcp_tls_client_why(t) ? mcp_tls_client_why(t) : "-",
               (unsigned long)mcp_tls_client_flags(t), (unsigned long)mcp_tls_in_use(t), (unsigned long)base);
        fflush(stdout);
        if (mcp_tls_in_use(t) != base) bad = 1;
        plat_done(&P);
    }
    printf("block %lu, arena peak %lu, refused %lu\n", (unsigned long)size, (unsigned long)mcp_tls_peak(t), (unsigned long)mcp_tls_refused(t));
    mcp_tls_free(t);
    printf("instances left %d\n", mcp_tls_instances());
    free(mem);
    free(ca);
    return bad || mcp_tls_instances();
}
