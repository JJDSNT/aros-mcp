/* allocbench - ISSUE-0013 T2: what the per-instance arena and the mutexes cost inside the
 * computation of a handshake. With the T2 mbedTLS (threading on), times an ECDH P-256 exchange
 * and an ECDSA P-256 signature (the server's work in a handshake) under four allocators:
 *   A  the arena alone, mutexes doing nothing
 *   B  the arena behind a lock and the calling task's lookup (T2's a_calloc/a_free), mutexes nothing
 *   C  B with real mutexes (T2 as built)
 *   D  memory_buffer_alloc (T1's pool), mutexes nothing
 *   E  the arena found by the calling task without a lock (mcp_tls.c after this measurement), real mutexes
 * A fixed "random" generator: a measurement, no security. Output: per variant, the median of
 * ROUNDS rounds in ms, and the allocations of one round (not counted for D).
 * Build: tests/tls/allocbench.sh. */
#include "../../src/net/mcp_arena.h"
#include <mbedtls/ecdh.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/platform.h>
#include <mbedtls/threading.h>
#include <mbedtls/memory_buffer_alloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#ifdef __AROS__
#include <proto/exec.h>
static struct SignalSemaphore sem;
static void lk(void) { ObtainSemaphore(&sem); }
static void ul(void) { ReleaseSemaphore(&sem); }
static void *self(void) { return FindTask(NULL); }
static void m_init(mbedtls_threading_mutex_t *m) { memset(&m->s, 0, sizeof m->s); InitSemaphore(&m->s); m->ok = 1; }
static void m_free(mbedtls_threading_mutex_t *m) { m->ok = 0; }
static int m_lock(mbedtls_threading_mutex_t *m) { ObtainSemaphore(&m->s); return 0; }
static int m_unlock(mbedtls_threading_mutex_t *m) { ReleaseSemaphore(&m->s); return 0; }
#else
#include <pthread.h>
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static void lk(void) { pthread_mutex_lock(&mx); }
static void ul(void) { pthread_mutex_unlock(&mx); }
static void *self(void) { return (void *)pthread_self(); }
static void m_init(mbedtls_threading_mutex_t *m) { pthread_mutex_init(&m->m, NULL); m->ok = 1; }
static void m_free(mbedtls_threading_mutex_t *m) { pthread_mutex_destroy(&m->m); m->ok = 0; }
static int m_lock(mbedtls_threading_mutex_t *m) { return pthread_mutex_lock(&m->m); }
static int m_unlock(mbedtls_threading_mutex_t *m) { return pthread_mutex_unlock(&m->m); }
#endif
static void n_init(mbedtls_threading_mutex_t *m) { m->ok = 1; }
static void n_free(mbedtls_threading_mutex_t *m) { m->ok = 0; }
static int n_lock(mbedtls_threading_mutex_t *m) { (void)m; return 0; }

static unsigned char mem[256 * 1024];
static mcp_arena ar;
static unsigned long allocs;
static struct { void *task; mcp_arena *a; } att[2];

static void *raw_calloc(size_t n, size_t s) { allocs++; return mcp_arena_alloc(&ar, n * s); }
static void raw_free(void *p) { mcp_arena_free(&ar, p); }
static void *t2_calloc(size_t n, size_t s)
{
    void *p, *me;
    mcp_arena *a = &ar;
    int i;
    allocs++;
    lk();
    me = self();
    for (i = 0; i < 2; i++) if (att[i].task == me) { a = att[i].a; break; }
    p = mcp_arena_alloc(a, n * s);
    ul();
    return p;
}
static void t2_free(void *p)
{
    void *me;
    mcp_arena *a = &ar;
    int i;
    if (!p) return;
    lk();
    me = self();
    for (i = 0; i < 2; i++) if (att[i].task == me) { a = att[i].a; break; }
    mcp_arena_free(a, p);
    ul();
}

static void *e_calloc(size_t n, size_t s)
{
    void *me = self();
    int i;
    allocs++;
    for (i = 0; i < 2; i++)
        if (__atomic_load_n(&att[i].a, __ATOMIC_ACQUIRE) && __atomic_load_n(&att[i].task, __ATOMIC_RELAXED) == me)
            return mcp_arena_alloc(att[i].a, n * s);
    return NULL;
}
static void e_free(void *p)
{
    void *me = self();
    int i;
    if (!p) return;
    for (i = 0; i < 2; i++)
        if (__atomic_load_n(&att[i].a, __ATOMIC_ACQUIRE) && __atomic_load_n(&att[i].task, __ATOMIC_RELAXED) == me &&
            mcp_arena_owns(att[i].a, p)) { mcp_arena_free(att[i].a, p); return; }
}

static int rng(void *ctx, unsigned char *b, size_t n)
{
    unsigned long *x = ctx;
    size_t i;
    for (i = 0; i < n; i++) { *x = *x * 1103515245ul + 12345ul; b[i] = (unsigned char)(*x >> 16); }
    return 0;
}

static double now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

#define ROUNDS 3
static int one(const char *name, double *med)
{
    mbedtls_ecp_group g;
    mbedtls_mpi d1, d2, z, r, s;
    mbedtls_ecp_point q1, q2;
    unsigned char hash[32] = { 1, 2, 3 };
    unsigned long seed = 42;
    double t[ROUNDS], x;
    unsigned long a0 = 0;
    int k, i, j, rc = 0;
    for (k = 0; k < ROUNDS && !rc; k++) {
        double t0;
        mbedtls_ecp_group_init(&g); mbedtls_mpi_init(&d1); mbedtls_mpi_init(&d2); mbedtls_mpi_init(&z);
        mbedtls_mpi_init(&r); mbedtls_mpi_init(&s); mbedtls_ecp_point_init(&q1); mbedtls_ecp_point_init(&q2);
        allocs = 0;
        t0 = now_ms();
        rc |= mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1);
        rc |= mbedtls_ecp_gen_keypair(&g, &d1, &q1, rng, &seed);         /* the ephemeral key */
        rc |= mbedtls_ecp_gen_keypair(&g, &d2, &q2, rng, &seed);         /* stands for the peer's */
        rc |= mbedtls_ecdh_compute_shared(&g, &z, &q2, &d1, rng, &seed); /* the exchange */
        rc |= mbedtls_ecdsa_sign(&g, &r, &s, &d1, hash, 32, rng, &seed); /* CertificateVerify */
        t[k] = now_ms() - t0;
        if (!k) a0 = allocs;
        mbedtls_ecp_group_free(&g); mbedtls_mpi_free(&d1); mbedtls_mpi_free(&d2); mbedtls_mpi_free(&z);
        mbedtls_mpi_free(&r); mbedtls_mpi_free(&s); mbedtls_ecp_point_free(&q1); mbedtls_ecp_point_free(&q2);
    }
    for (i = 0; i < ROUNDS; i++) for (j = i + 1; j < ROUNDS; j++) if (t[j] < t[i]) { x = t[i]; t[i] = t[j]; t[j] = x; }
    *med = t[ROUNDS / 2];
    printf("%s: median %.0f ms (min %.0f, max %.0f), %lu allocations a round%s\n", name, t[ROUNDS / 2], t[0],
           t[ROUNDS - 1], a0, rc ? "  ERROR" : "");
    fflush(stdout);
    return rc;
}

int main(void)
{
    double a, b, c, dd, e;
    int rc = 0;
#ifdef __AROS__
    InitSemaphore(&sem);
#endif
    att[0].task = self(); att[0].a = &ar;
    mcp_arena_init(&ar, mem, sizeof mem);

    mbedtls_threading_set_alt(n_init, n_free, n_lock, n_lock);
    mbedtls_platform_set_calloc_free(raw_calloc, raw_free);
    rc |= one("A arena alone", &a);
    mbedtls_platform_set_calloc_free(t2_calloc, t2_free);
    rc |= one("B arena + lock + task lookup", &b);
    mbedtls_threading_free_alt();
    mbedtls_threading_set_alt(m_init, m_free, m_lock, m_unlock);
    rc |= one("C B + real mutexes (T2)", &c);
    mbedtls_threading_free_alt();
    mbedtls_threading_set_alt(n_init, n_free, n_lock, n_lock);
    mbedtls_memory_buffer_alloc_init(mem, sizeof mem);    /* sets its own calloc and free (not counted) */
    rc |= one("D memory_buffer_alloc (T1)", &dd);
    mbedtls_memory_buffer_alloc_free();
    mbedtls_threading_free_alt();
    mbedtls_threading_set_alt(m_init, m_free, m_lock, m_unlock);
    mcp_arena_init(&ar, mem, sizeof mem);
    mbedtls_platform_set_calloc_free(e_calloc, e_free);
    rc |= one("E arena by task, no lock, real mutexes", &e);
    printf("relative to A: B %+.1f%%, C %+.1f%%, D %+.1f%%, E %+.1f%%\n", (b / a - 1) * 100, (c / a - 1) * 100,
           (dd / a - 1) * 100, (e / a - 1) * 100);
    return rc != 0;
}
