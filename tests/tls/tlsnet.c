/* tlsnet server PORT COUNT ec|rsa  - answers COUNT connections, one at a time
 * tlsnet client IP PORT ec|rsa     - one request; the peer's certificate must verify
 * Interoperability with another TLS implementation. testkeys.h is generated. */
#include "../../src/net/plat.h"
#ifndef CLIENT_ONLY
#define WITH_SERVER
#endif
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/error.h>
#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "testkeys.h"

static mbedtls_ctr_drbg_context drbg;
static mbedtls_entropy_context ent;

static int wait_fd(int fd, int write, long ms)
{
    fd_set r, w;
    FD_ZERO(&r);
    FD_ZERO(&w);
    FD_SET(fd, write ? &w : &r);
    plat_select(fd + 1, &r, &w, ms);
    return FD_ISSET(fd, write ? &w : &r);
}
static int tx(void *c, const unsigned char *b, size_t n)
{
    long k = plat_send(*(int *)c, (const char *)b, n);
    return k == PLAT_AGAIN ? MBEDTLS_ERR_SSL_WANT_WRITE : k < 0 ? -1 : (int)k;
}
static int rx(void *c, unsigned char *b, size_t n)
{
    long k = plat_recv(*(int *)c, (char *)b, n);
    return k == PLAT_AGAIN ? MBEDTLS_ERR_SSL_WANT_READ : k < 0 ? -1 : (int)k;
}
static int retry(int fd, int rc)
{
    if (rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) return 1;
    if (rc == MBEDTLS_ERR_SSL_WANT_READ) return wait_fd(fd, 0, 15000);
    if (rc == MBEDTLS_ERR_SSL_WANT_WRITE) return wait_fd(fd, 1, 15000);
    return 0;
}

static int talk(int fd, int server, const char *crt, const char *key)
{
    static const char msg[] = "HTTP/1.1 200 OK\r\nContent-Length: 6\r\nConnection: close\r\n\r\nhello\n";
    static const char req[] = "GET / HTTP/1.0\r\n\r\n";
    const char *out = server ? msg : req;
    size_t n = strlen(out);
    unsigned char buf[2048];
    mbedtls_ssl_context s;
    mbedtls_ssl_config c;
    mbedtls_x509_crt cert;
    mbedtls_pk_context pk;
    uint32_t t = plat_ms(&net);
    int rc;

    mbedtls_ssl_init(&s);
    mbedtls_ssl_config_init(&c);
    mbedtls_x509_crt_init(&cert);
    mbedtls_pk_init(&pk);
    rc = mbedtls_x509_crt_parse(&cert, (const unsigned char *)crt, strlen(crt) + 1);
    if (!rc) rc = mbedtls_ssl_config_defaults(&c, server ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT,
                                              MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_rng(&c, mbedtls_ctr_drbg_random, &drbg);
#ifdef WITH_SERVER
    if (server) {
        if (!rc) rc = mbedtls_pk_parse_key(&pk, (const unsigned char *)key, strlen(key) + 1, NULL, 0, mbedtls_ctr_drbg_random, &drbg);
        if (!rc) rc = mbedtls_ssl_conf_own_cert(&c, &cert, &pk);
    } else
#endif
    {
        mbedtls_ssl_conf_ca_chain(&c, &cert, NULL);
        mbedtls_ssl_conf_authmode(&c, MBEDTLS_SSL_VERIFY_REQUIRED);
    }
    if (!rc) rc = mbedtls_ssl_setup(&s, &c);
    if (!rc && !server) rc = mbedtls_ssl_set_hostname(&s, "arosbox.local");
    mbedtls_ssl_set_bio(&s, &fd, tx, rx, NULL);
    while (!rc && (rc = mbedtls_ssl_handshake(&s)) != 0 && retry(fd, rc)) rc = 0;
    if (!rc) {
        printf("%s %s in %lu ms\n", mbedtls_ssl_get_version(&s), mbedtls_ssl_get_ciphersuite(&s), (unsigned long)(plat_ms(&net) - t));
        if (server) while ((rc = mbedtls_ssl_read(&s, buf, sizeof buf)) < 0 && retry(fd, rc)) ;
        if (rc >= 0) while ((rc = mbedtls_ssl_write(&s, (const unsigned char *)out, n)) < 0 && retry(fd, rc)) ;
        if (!server && rc > 0) {
            while ((rc = mbedtls_ssl_read(&s, buf, sizeof buf - 1)) < 0 && retry(fd, rc)) ;
            if (rc > 0) { buf[rc] = 0; printf("read %d bytes: %.15s\n", rc, buf); }
        }
        if (rc > 0) rc = 0;
        while (mbedtls_ssl_close_notify(&s) == MBEDTLS_ERR_SSL_WANT_WRITE && wait_fd(fd, 1, 2000)) ;
    }
    if (rc) {
        char e[120];
        mbedtls_strerror(rc, e, sizeof e);
        printf("FAILED -0x%x %s (verify 0x%lx)\n", (unsigned)-rc, e, (unsigned long)mbedtls_ssl_get_verify_result(&s));
    }
    mbedtls_ssl_free(&s);
    mbedtls_ssl_config_free(&c);
    mbedtls_x509_crt_free(&cert);
    mbedtls_pk_free(&pk);
    return rc;
}

int main(int argc, char **argv)
{
    int rsa = argc > 4 && !strcmp(argv[4], "rsa"), rc = 20, fd, i;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 5 || !plat_init()) return 20;
    mbedtls_entropy_init(&ent);
    mbedtls_ctr_drbg_init(&drbg);
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, NULL, 0) || psa_crypto_init()) return 20;
#ifdef WITH_SERVER
    if (!strcmp(argv[1], "server")) {
        int ls = plat_listen(0, (uint16_t)atoi(argv[2]));
        rc = 0;
        for (i = 0; ls >= 0 && i < atoi(argv[3]) && wait_fd(ls, 0, 60000); i++) {
            fd = plat_accept(ls);
            if (fd < 0) continue;
            rc |= talk(fd, 1, rsa ? rsa_crt : ec_crt, rsa ? rsa_key : ec_key);
            plat_close(fd);
        }
        if (ls >= 0) plat_close(ls);
    } else
#endif
    {
        unsigned a, b, c, d;
        (void)i;
        sscanf(argv[2], "%u.%u.%u.%u", &a, &b, &c, &d);
        fd = plat_connect(a << 24 | b << 16 | c << 8 | d, (uint16_t)atoi(argv[3]));
        if (fd >= 0 && wait_fd(fd, 1, 10000) && plat_connected(fd)) rc = talk(fd, 0, rsa ? rsa_crt : ec_crt, NULL);
        else printf("cannot connect\n");
        if (fd >= 0) plat_close(fd);
    }
    plat_done();
    return rc ? 10 : 0;
}
