/* mcp_transport over mbedTLS 3.6 (ISSUE-0013). See mcp_tls.h for the contract. */
#include "mcp_tls.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/memory_buffer_alloc.h>
#include <mbedtls/platform.h>
#include <psa/crypto.h>
#include <string.h>

typedef struct {
    mbedtls_ssl_context ssl;
    plat *p;
    int fd, used, dir;              /* dir: the last AGAIN, 1 write, 0 read, -1 none */
} slot;

struct mcp_tls {
    mcp_transport t;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cert;
    mbedtls_pk_context key;
    mbedtls_entropy_context ent;
    mbedtls_ctr_drbg_context drbg;
    int conns;
    slot *s;
    unsigned char *pool;
    size_t pool_size;
};

static int in_use;                  /* one context per program: mbedTLS has global state here */

#define ALIGN(n) (((n) + 15) & ~(size_t)15)

size_t mcp_tls_size(int conns, size_t heap)
{
    if (conns < 1 || conns > 64) return 0;
    if (!heap) heap = MCP_TLS_HEAP;
    return ALIGN(sizeof(struct mcp_tls)) + ALIGN((size_t)conns * sizeof(slot)) + MCP_TLS_BASE + (size_t)conns * heap;
}

static int bio_send(void *v, const unsigned char *b, size_t n)
{
    slot *s = v;
    long k = plat_send(s->p, s->fd, (const char *)b, n);
    if (k == PLAT_AGAIN) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return k < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : (int)k;
}

static int bio_recv(void *v, unsigned char *b, size_t n)
{
    slot *s = v;
    long k = plat_recv(s->p, s->fd, (char *)b, n);
    if (k == PLAT_AGAIN) return MBEDTLS_ERR_SSL_WANT_READ;
    return k < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : (int)k;
}

/* An mbedTLS result as the loop's: AGAIN with its direction, or a failure. */
static int again(slot *s, int rc)
{
    if (rc == MBEDTLS_ERR_SSL_WANT_READ) { s->dir = 0; return 1; }
    if (rc == MBEDTLS_ERR_SSL_WANT_WRITE) { s->dir = 1; return 1; }
    return 0;
}

static int t_open(void *ctx, int i, plat *p, int fd)
{
    mcp_tls *t = ctx;
    slot *s = &t->s[i];
    mbedtls_ssl_init(&s->ssl);
    if (mbedtls_ssl_setup(&s->ssl, &t->conf) != 0) {   /* its buffers: from the pool */
        mbedtls_ssl_free(&s->ssl);
        return -1;
    }
    s->p = p;
    s->fd = fd;
    s->used = 1;
    s->dir = -1;
    mbedtls_ssl_set_bio(&s->ssl, s, bio_send, bio_recv, NULL);
    return 0;
}

static int t_handshake(void *ctx, int i)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    int rc = mbedtls_ssl_handshake(&s->ssl);
    if (rc == 0) { s->dir = -1; return MCP_T_DONE; }
    return again(s, rc) ? MCP_T_AGAIN : MCP_T_FAIL;
}

static long t_recv(void *ctx, int i, char *b, size_t n)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    int rc = mbedtls_ssl_read(&s->ssl, (unsigned char *)b, n);
    if (rc > 0) { s->dir = -1; return rc; }
    if (rc == 0 || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
    if (rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) { s->dir = 0; return PLAT_AGAIN; }
    return again(s, rc) ? PLAT_AGAIN : PLAT_ERROR;
}

static long t_send(void *ctx, int i, const char *b, size_t n)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    int rc = mbedtls_ssl_write(&s->ssl, (const unsigned char *)b, n);
    if (rc >= 0) { s->dir = -1; return rc; }
    return again(s, rc) ? PLAT_AGAIN : PLAT_ERROR;
}

static int t_wants(void *ctx, int i) { return ((mcp_tls *)ctx)->s[i].dir; }

static size_t t_pending(void *ctx, int i)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    return s->used ? mbedtls_ssl_get_bytes_avail(&s->ssl) : 0;
}

static void t_shutdown(void *ctx, int i)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    if (s->used) mbedtls_ssl_close_notify(&s->ssl);     /* one try: the loop does not wait for it */
}

static void t_close(void *ctx, int i)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    if (!s->used) return;
    mbedtls_ssl_free(&s->ssl);                          /* back to the pool */
    s->used = 0;
}

const char *mcp_tls_init(void *mem, size_t size, int conns, size_t heap,
                         const char *cert_pem, const char *key_pem, mcp_tls **out)
{
    mcp_tls *t = mem;
    char *m = mem;
    size_t need = mcp_tls_size(conns, heap);
    if (!need) return "TLS: invalid number of connections";
    if (size < need) return "TLS: block too small";
    if (in_use) return "TLS: already in use in this program (mbedTLS is built without threads)";
    if (!heap) heap = MCP_TLS_HEAP;
    memset(mem, 0, ALIGN(sizeof *t) + ALIGN((size_t)conns * sizeof(slot)));
    t->conns = conns;
    m += ALIGN(sizeof *t);
    t->s = (slot *)m;
    m += ALIGN((size_t)conns * sizeof(slot));
    t->pool = (unsigned char *)m;
    t->pool_size = MCP_TLS_BASE + (size_t)conns * heap;
    in_use = 1;
    mbedtls_memory_buffer_alloc_init(t->pool, t->pool_size);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_x509_crt_init(&t->cert);
    mbedtls_pk_init(&t->key);
    mbedtls_entropy_init(&t->ent);
    mbedtls_ctr_drbg_init(&t->drbg);
    {
        const char *why = NULL;
        if (psa_crypto_init() != PSA_SUCCESS) why = "TLS: no entropy for PSA (no entropy.resource?)";
        else if (mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->ent, (const unsigned char *)"aros-mcp tls", 12))
            why = "TLS: no entropy source (entropy.resource): refused, not weakened";
        else if (mbedtls_x509_crt_parse(&t->cert, (const unsigned char *)cert_pem, strlen(cert_pem) + 1))
            why = "TLS: the certificate is not a PEM certificate";
        else if (mbedtls_pk_parse_key(&t->key, (const unsigned char *)key_pem, strlen(key_pem) + 1, NULL, 0,
                                      mbedtls_ctr_drbg_random, &t->drbg))
            why = "TLS: the key is not a PEM private key (or is protected)";
        else if (mbedtls_pk_check_pair(&t->cert.pk, &t->key, mbedtls_ctr_drbg_random, &t->drbg))
            why = "TLS: the key does not belong to the certificate";
        else if (mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                             MBEDTLS_SSL_PRESET_DEFAULT))
            why = "TLS: configuration refused";
        else {
            mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
            mbedtls_ssl_conf_min_tls_version(&t->conf, MBEDTLS_SSL_VERSION_TLS1_2);
            /* No ALPN in the port's configuration: HTTP/1.1 is what a client assumes without it. */
            if (mbedtls_ssl_conf_own_cert(&t->conf, &t->cert, &t->key)) why = "TLS: certificate refused";
        }
        if (why) {
            mcp_tls_free(t);
            return why;
        }
    }
    t->t.ctx = t;
    t->t.open = t_open;
    t->t.handshake = t_handshake;
    t->t.recv = t_recv;
    t->t.send = t_send;
    t->t.wants_write = t_wants;
    t->t.pending = t_pending;
    t->t.shutdown = t_shutdown;
    t->t.close = t_close;
    *out = t;
    return NULL;
}

const mcp_transport *mcp_tls_transport(mcp_tls *t) { return &t->t; }

size_t mcp_tls_peak(mcp_tls *t)
{
#ifdef MBEDTLS_MEMORY_DEBUG
    size_t max_used, max_blocks;
    mbedtls_memory_buffer_alloc_max_get(&max_used, &max_blocks);
    (void)t;
    return max_used;
#else
    (void)t;
    return 0;                       /* counted only in a build with MBEDTLS_MEMORY_DEBUG */
#endif
}

size_t mcp_tls_in_use(mcp_tls *t)
{
#ifdef MBEDTLS_MEMORY_DEBUG
    size_t used, blocks;
    mbedtls_memory_buffer_alloc_cur_get(&used, &blocks);
    (void)t;
    return used;
#else
    (void)t;
    return 0;
#endif
}

void mcp_tls_free(mcp_tls *t)
{
    int i;
    for (i = 0; i < t->conns; i++) t_close(t, i);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->cert);
    mbedtls_pk_free(&t->key);
    mbedtls_ctr_drbg_free(&t->drbg);
    mbedtls_entropy_free(&t->ent);
    mbedtls_psa_crypto_free();
    mbedtls_memory_buffer_alloc_free();
    in_use = 0;
}
