/* tlsbench [rounds] - TLS client and server in one program, joined by memory:
 * time, heap and stack of each side, with no network. testkeys.h is generated. */
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/platform.h>
#include <mbedtls/error.h>
#include <mbedtls/pk.h>
#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "testkeys.h"
#ifdef __AROS__
#include <proto/exec.h>
#include <proto/dos.h>
#include <devices/timer.h>
#include <proto/timer.h>
struct Device *TimerBase;
static struct timerequest tr;
static double now(void) { struct timeval t; GetSysTime(&t); return t.tv_secs * 1e3 + t.tv_micro / 1e3; }
#else
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#endif

/* Heap: total, peak and number of allocations, per side. */
static struct { long cur, peak, n; } heap[2];
static int side;
typedef union { struct { size_t n; int side; } h; double align[2]; } hdr;
static void *xcalloc(size_t a, size_t b)
{
    hdr *p;
    if (b && a > (size_t)-1 / b) return NULL;
    p = calloc(1, a * b + sizeof *p);
    if (!p) return NULL;
    p->h.n = a * b;
    p->h.side = side;
    heap[side].cur += (long)(a * b);
    heap[side].n++;
    if (heap[side].cur > heap[side].peak) heap[side].peak = heap[side].cur;
    return p + 1;
}
static void xfree(void *v)
{
    hdr *p = v;
    if (!p) return;
    p--;
    heap[p->h.side].cur -= (long)p->h.n;
    free(p);
}

/* Stack: paints a large area below and looks how deep it was touched. */
#define PAINT 40000
static char *painted;
static void __attribute__((noinline)) paint(void)
{
    volatile char area[PAINT];
    size_t i;
    for (i = 0; i < PAINT; i++) area[i] = (char)0xA5;
    painted = (char *)area;
}
static long __attribute__((noinline)) used(void)
{
    size_t i;
    for (i = 0; i < PAINT && painted[i] == (char)0xA5; i++) ;
    return (long)(PAINT - i);
}

typedef struct { unsigned char b[40000]; size_t n, total; } pipe_t;
static pipe_t to[2];
static int tx(void *c, const unsigned char *b, size_t n)
{
    pipe_t *p = &to[1 - *(int *)c];
    if (n > sizeof p->b - p->n) n = sizeof p->b - p->n;
    if (!n) return MBEDTLS_ERR_SSL_WANT_WRITE;
    memcpy(p->b + p->n, b, n);
    p->n += n;
    p->total += n;
    return (int)n;
}
static int rx(void *c, unsigned char *b, size_t n)
{
    pipe_t *p = &to[*(int *)c];
    if (!p->n) return MBEDTLS_ERR_SSL_WANT_READ;
    if (n > p->n) n = p->n;
    memcpy(b, p->b, n);
    memmove(p->b, p->b + n, p->n - n);
    p->n -= n;
    return (int)n;
}

static mbedtls_ctr_drbg_context drbg;

static int bench(const char *name, const char *key, const char *crt, int ver, int rounds)
{
    mbedtls_x509_crt cert;
    mbedtls_pk_context pk;
    double ms[2] = { 0, 0 }, data = 0;
    long stack[2] = { 0, 0 };
    size_t hs[2] = { 0, 0 };
    int r, i, k, rc = 0;

    mbedtls_x509_crt_init(&cert);
    mbedtls_pk_init(&pk);
    rc = mbedtls_x509_crt_parse(&cert, (const unsigned char *)crt, strlen(crt) + 1);
    if (!rc) rc = mbedtls_pk_parse_key(&pk, (const unsigned char *)key, strlen(key) + 1, NULL, 0, mbedtls_ctr_drbg_random, &drbg);
    if (rc) { printf("%s: key material -0x%x\n", name, -rc); return 1; }
    heap[0].peak = heap[0].cur;
    heap[1].peak = heap[1].cur;
    for (r = 0; r < rounds && !rc; r++) {
        mbedtls_ssl_context s[2];
        mbedtls_ssl_config c[2];
        int id[2] = { 0, 1 }, done[2] = { 0, 0 }, steps = 0;
        long base[2];
        to[0].n = to[1].n = to[0].total = to[1].total = 0;
        for (i = 0; i < 2 && !rc; i++) {
            side = i;
            base[i] = heap[i].cur;
            mbedtls_ssl_init(&s[i]);
            mbedtls_ssl_config_init(&c[i]);
            rc = mbedtls_ssl_config_defaults(&c[i], i ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT,
                                             MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
            mbedtls_ssl_conf_rng(&c[i], mbedtls_ctr_drbg_random, &drbg);
            mbedtls_ssl_conf_min_tls_version(&c[i], ver);
            mbedtls_ssl_conf_max_tls_version(&c[i], ver);
            if (i) { if (!rc) rc = mbedtls_ssl_conf_own_cert(&c[i], &cert, &pk); }
            else { mbedtls_ssl_conf_ca_chain(&c[i], &cert, NULL); mbedtls_ssl_conf_authmode(&c[i], MBEDTLS_SSL_VERIFY_REQUIRED); }
            if (!rc) rc = mbedtls_ssl_setup(&s[i], &c[i]);
            if (!rc && !i) rc = mbedtls_ssl_set_hostname(&s[i], "arosbox.local");
            mbedtls_ssl_set_bio(&s[i], &id[i], tx, rx, NULL);
        }
        while (!rc && !(done[0] && done[1]) && ++steps < 200)
            for (i = 0; i < 2 && !rc; i++) {
                double t;
                if (done[i]) continue;
                side = i;
                paint();
                t = now();
                k = mbedtls_ssl_handshake(&s[i]);
                ms[i] += now() - t;
                if (used() > stack[i]) stack[i] = used();
                if (k == 0) done[i] = 1;
                else if (k != MBEDTLS_ERR_SSL_WANT_READ && k != MBEDTLS_ERR_SSL_WANT_WRITE) rc = k;
            }
        if (!rc && !(done[0] && done[1])) rc = -1;
        hs[0] = to[0].total;
        hs[1] = to[1].total;
        if (!rc) {
            /* 64 KB client to server, the bulk cost */
            static unsigned char buf[4096];
            size_t sent = 0, got = 0;
            double t = now();
            while (got < 65536 && !rc) {
                side = 0;
                if (sent < 65536) { k = mbedtls_ssl_write(&s[0], buf, sizeof buf); if (k > 0) sent += (size_t)k; else if (k != MBEDTLS_ERR_SSL_WANT_WRITE && k != MBEDTLS_ERR_SSL_WANT_READ) rc = k; }
                side = 1;
                while ((k = mbedtls_ssl_read(&s[1], buf, sizeof buf)) > 0) got += (size_t)k;
                if (k != MBEDTLS_ERR_SSL_WANT_READ) rc = k ? k : -2;
            }
            data += now() - t;
        }
        if (!r && !rc)
            printf("%s %s %s\n", name, mbedtls_ssl_get_version(&s[1]), mbedtls_ssl_get_ciphersuite(&s[1]));
        if (rc) {
            char e[200];
            mbedtls_x509_crt_verify_info(e, sizeof e, "  verify: ", mbedtls_ssl_get_verify_result(&s[0]));
            printf("%s", e);
        }
        for (i = 0; i < 2; i++) {
            side = i;
            mbedtls_ssl_free(&s[i]);
            mbedtls_ssl_config_free(&c[i]);
            if (heap[i].cur != base[i]) printf("  side %d keeps %ld bytes\n", i, heap[i].cur - base[i]);
        }
    }
    if (rc) { char e[120]; mbedtls_strerror(rc, e, sizeof e); printf("%s FAILED -0x%x %s\n", name, (unsigned)-rc, e); }
    else {
        printf("  handshake ms: client %.1f server %.1f; 64 KB both sides %.1f ms\n", ms[0] / rounds, ms[1] / rounds, data / rounds);
        printf("  heap peak: client %ld server %ld; stack: client %ld server %ld%s\n", heap[0].peak, heap[1].peak,
               stack[0], stack[1], stack[0] >= PAINT - 64 || stack[1] >= PAINT - 64 ? " (PAINT TOO SMALL)" : "");
        printf("  handshake bytes: to client %lu, to server %lu\n", (unsigned long)hs[0], (unsigned long)hs[1]);
    }
    side = 0;
    mbedtls_x509_crt_free(&cert);
    mbedtls_pk_free(&pk);
    return rc != 0;
}

static int fixed_seed(void *c, unsigned char *b, size_t n)
{
    (void)c;
    memset(b, 0x5A, n);
    return 0;
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 10, rc, bad = 0;
    mbedtls_entropy_context ent;
    double t;
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef __AROS__
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    {
        struct Task *me = FindTask(NULL);
        printf("stack of this task: %lu\n", (unsigned long)((char *)me->tc_SPUpper - (char *)me->tc_SPLower));
    }
#endif
    mbedtls_platform_set_calloc_free(xcalloc, xfree);
    mbedtls_entropy_init(&ent);
    mbedtls_ctr_drbg_init(&drbg);
    t = now();
    rc = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, (const unsigned char *)"tlsbench", 8);
    {
        mbedtls_time_t tt = time(NULL);
        printf("time() = %s", asctime(gmtime(&tt)));
    }
    printf("entropy seed: rc -0x%x, %.1f ms\n", (unsigned)-rc, now() - t);
    if (rc) {
        /* Timing only: a fixed seed, so that the rest can still be measured. */
        printf("NO ENTROPY SOURCE: going on with a FIXED TEST SEED\n");
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_ctr_drbg_init(&drbg);
        rc = mbedtls_ctr_drbg_seed(&drbg, fixed_seed, NULL, (const unsigned char *)"tlsbench", 8);
        if (rc) return 20;
    }
    t = now();
    rc = (int)psa_crypto_init();
    printf("psa_crypto_init: %d, %.1f ms, heap %ld\n", rc, now() - t, heap[0].cur);
    bad += bench("ecdsa-p256", ec_key, ec_crt, MBEDTLS_SSL_VERSION_TLS1_3, rounds);
    bad += bench("ecdsa-p256", ec_key, ec_crt, MBEDTLS_SSL_VERSION_TLS1_2, rounds);
    bad += bench("rsa-2048", rsa_key, rsa_crt, MBEDTLS_SSL_VERSION_TLS1_3, rounds);
    bad += bench("rsa-2048", rsa_key, rsa_crt, MBEDTLS_SSL_VERSION_TLS1_2, rounds);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&ent);
#ifdef __AROS__
    CloseDevice((struct IORequest *)&tr);
#endif
    return bad;
}
