/* mcp_transport over mbedTLS 3.6 (ISSUE-0013). See mcp_tls.h for the contract. */
#include "mcp_tls.h"
#include "mcp_arena.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform.h>
#include <mbedtls/threading.h>
#include <mbedtls/cipher.h>
#include <mbedtls/ecp.h>
#include <mbedtls/aes.h>
#include <psa/crypto.h>
#include <stdint.h>
#include <string.h>
#ifdef __AROS__
#include <proto/exec.h>
#endif

/* ---- the platform: mutexes for mbedTLS, the calling task, a lock for the registry ---- */
#ifdef __AROS__
static void m_init(mbedtls_threading_mutex_t *m) { memset(&m->s, 0, sizeof m->s); InitSemaphore(&m->s); m->ok = 1; }
static void m_free(mbedtls_threading_mutex_t *m) { m->ok = 0; }
static int m_lock(mbedtls_threading_mutex_t *m)
{
    if (!m->ok) return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    ObtainSemaphore(&m->s);
    return 0;
}
static int m_unlock(mbedtls_threading_mutex_t *m)
{
    if (!m->ok) return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    ReleaseSemaphore(&m->s);
    return 0;
}
static uintptr_t me(void) { return (uintptr_t)FindTask(NULL); }
static struct SignalSemaphore reg_sem, up_sem;
static int sems_ready;
static void sems(void)
{
    if (!sems_ready) {                      /* once, before any other task can be here */
        Forbid();
        if (!sems_ready) { InitSemaphore(&reg_sem); InitSemaphore(&up_sem); sems_ready = 1; }
        Permit();
    }
}
static void reg_lock(void) { sems(); ObtainSemaphore(&reg_sem); }
static void reg_unlock(void) { ReleaseSemaphore(&reg_sem); }
static void up_lock(void) { sems(); ObtainSemaphore(&up_sem); }
static void up_unlock(void) { ReleaseSemaphore(&up_sem); }
#else
static void m_init(mbedtls_threading_mutex_t *m) { m->ok = pthread_mutex_init(&m->m, NULL) == 0; }
static void m_free(mbedtls_threading_mutex_t *m) { if (m->ok) pthread_mutex_destroy(&m->m); m->ok = 0; }
static int m_lock(mbedtls_threading_mutex_t *m)
{
    return m->ok && pthread_mutex_lock(&m->m) == 0 ? 0 : MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
}
static int m_unlock(mbedtls_threading_mutex_t *m)
{
    return m->ok && pthread_mutex_unlock(&m->m) == 0 ? 0 : MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
}
static uintptr_t me(void) { return (uintptr_t)pthread_self(); }
static pthread_mutex_t reg_mx = PTHREAD_MUTEX_INITIALIZER, up_mx = PTHREAD_MUTEX_INITIALIZER;
static void reg_lock(void) { pthread_mutex_lock(&reg_mx); }
static void reg_unlock(void) { pthread_mutex_unlock(&reg_mx); }
static void up_lock(void) { pthread_mutex_lock(&up_mx); }
static void up_unlock(void) { pthread_mutex_unlock(&up_mx); }
#endif

/* ---- the arenas, chosen by the calling task ----
 * About 43 000 allocations and frees per handshake's computation: on m68k a semaphore around each
 * cost 20 % of it (tests/tls/allocbench.c). So the common path takes no lock:
 * - a task only ever looks up its own entry in `attached`, and that entry is written only by the
 *   task itself (attach, detach) or by mcp_tls_free once no attached task uses the instance; the
 *   lookup reads it with atomic loads, writers serialise on the registry lock;
 * - an instance's arena is used by its attached task only (mcp_tls.h), so allocating from it, or
 *   freeing one of its blocks, needs no lock;
 * - the global arena (unattached tasks: PSA's own state) and a block freed by a task that does not
 *   own it go through the registry lock. */
#define MAX_ATTACHED 32
static struct { uintptr_t task; mcp_arena *arena; } attached[MAX_ATTACHED];
static int n_hi;                                    /* entries in use lie below this index */
static mcp_arena *arenas[MAX_ATTACHED];             /* every live instance's, for frees */
static int n_arenas;
static mcp_arena global_arena;
static unsigned char global_mem[MCP_TLS_GLOBAL];
static int instances;

static mcp_arena *own_arena(uintptr_t t)            /* no lock: see above */
{
    int i, n = __atomic_load_n(&n_hi, __ATOMIC_ACQUIRE);
    for (i = 0; i < n; i++) {
        mcp_arena *a = __atomic_load_n(&attached[i].arena, __ATOMIC_ACQUIRE);
        if (a && __atomic_load_n(&attached[i].task, __ATOMIC_RELAXED) == t) return a;
    }
    return NULL;
}

static void *a_calloc(size_t n, size_t size)
{
    mcp_arena *a;
    void *p;
    if (size && n > (size_t)-1 / size) return NULL;
    if ((a = own_arena(me())) != NULL) return mcp_arena_alloc(a, n * size);
    reg_lock();
    p = mcp_arena_alloc(&global_arena, n * size);
    reg_unlock();
    return p;
}

static void a_free(void *p)
{
    mcp_arena *a;
    int i;
    if (!p) return;
    if ((a = own_arena(me())) != NULL && mcp_arena_owns(a, p)) { mcp_arena_free(a, p); return; }
    reg_lock();
    a = &global_arena;
    for (i = 0; i < n_arenas; i++) if (mcp_arena_owns(arenas[i], p)) { a = arenas[i]; break; }
    mcp_arena_free(a, p);                   /* ignores what is not its own */
    reg_unlock();
}

static int attach_task(mcp_arena *a, uintptr_t t)
{
    int i, free_at = -1, rc = 0;
    reg_lock();
    for (i = 0; i < n_hi; i++) {
        mcp_arena *x = attached[i].arena;
        if (x && attached[i].task == t) break;      /* one arena per task at a time */
        if (!x && free_at < 0) free_at = i;
    }
    if (i < n_hi) rc = attached[i].arena == a ? 0 : -1;
    else {
        if (free_at < 0 && n_hi < MAX_ATTACHED) free_at = n_hi;
        if (free_at < 0) rc = -1;
        else {
            __atomic_store_n(&attached[free_at].task, t, __ATOMIC_RELAXED);
            __atomic_store_n(&attached[free_at].arena, a, __ATOMIC_RELEASE);
            if (free_at == n_hi) __atomic_store_n(&n_hi, n_hi + 1, __ATOMIC_RELEASE);
        }
    }
    reg_unlock();
    return rc;
}

static void detach_task(mcp_arena *a, uintptr_t t, int all)
{
    int i;
    reg_lock();
    for (i = 0; i < n_hi; i++)
        if (attached[i].arena == a && (all || attached[i].task == t))
            __atomic_store_n(&attached[i].arena, (mcp_arena *)NULL, __ATOMIC_RELEASE);
    reg_unlock();
}

/* ---- the global state, set up by the first instance and taken down by the last ----
 * Under its own lock: PSA allocates while it starts, and allocating takes the registry's. */
static const char *global_up(void)
{
    const char *why = NULL;
    up_lock();
    if (instances++ == 0) {
        mcp_arena_init(&global_arena, global_mem, sizeof global_mem);
        mbedtls_threading_set_alt(m_init, m_free, m_lock, m_unlock);
        mbedtls_platform_set_calloc_free(a_calloc, a_free);
        if (psa_crypto_init() != PSA_SUCCESS) why = "TLS: no entropy for PSA (no entropy.resource?)";
        else {
            /* Tables mbedTLS builds on first use, without a lock: built now, once. */
            mbedtls_aes_context aes;
            unsigned char k[16] = { 0 };
            mbedtls_aes_init(&aes);
            mbedtls_aes_setkey_enc(&aes, k, 128);
            mbedtls_aes_free(&aes);
            (void)mbedtls_ecp_grp_id_list();
            (void)mbedtls_cipher_list();
            (void)mbedtls_ssl_list_ciphersuites();
        }
        if (why) {
            instances = 0;
            mbedtls_psa_crypto_free();
            mbedtls_threading_free_alt();
        }
    }
    up_unlock();
    return why;
}

static void global_down(void)
{
    up_lock();
    if (--instances == 0) {
        mbedtls_psa_crypto_free();
        mbedtls_threading_free_alt();
    }
    up_unlock();
}

int mcp_tls_instances(void) { return instances; }
size_t mcp_tls_global_peak(void) { return global_arena.peak; }

/* ---- an instance ---- */
typedef struct {
    mbedtls_ssl_context ssl;
    mcp_tio io;
    int used, dir;                  /* dir: the last AGAIN, 1 write, 0 read, -1 none */
} slot;

struct mcp_tls {
    mcp_transport t;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cert;
    mbedtls_pk_context key;
    mbedtls_entropy_context ent;
    mbedtls_ctr_drbg_context drbg;
    mcp_arena arena;
    int conns, registered;
    slot *s;
    int client;                     /* T4: a client instance (verifies the server) */
    char name[256];                 /* the server's name to verify, for the next open */
    uint32_t vflags;                /* the last handshake's verification flags */
    int vrc;                        /* and its mbedTLS result */
};

#define ALIGN(n) (((n) + 15) & ~(size_t)15)

size_t mcp_tls_size(int conns, size_t heap)
{
    if (conns < 1 || conns > 64) return 0;
    if (!heap) heap = MCP_TLS_HEAP;
    return ALIGN(sizeof(struct mcp_tls)) + ALIGN((size_t)conns * sizeof(slot)) + MCP_TLS_BASE + (size_t)conns * heap + 16;
}

static int bio_send(void *v, const unsigned char *b, size_t n)
{
    slot *s = v;
    long k = s->io.send(s->io.ctx, (const char *)b, n);
    if (k == PLAT_AGAIN) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return k < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : (int)k;
}

static int bio_recv(void *v, unsigned char *b, size_t n)
{
    slot *s = v;
    long k = s->io.recv(s->io.ctx, (char *)b, n);
    if (k == PLAT_AGAIN) return MBEDTLS_ERR_SSL_WANT_READ;
    return k < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : (int)k;
}

static int again(slot *s, int rc)
{
    if (rc == MBEDTLS_ERR_SSL_WANT_READ) { s->dir = 0; return 1; }
    if (rc == MBEDTLS_ERR_SSL_WANT_WRITE) { s->dir = 1; return 1; }
    return 0;
}

static int t_open(void *ctx, int i, const mcp_tio *io)
{
    mcp_tls *t = ctx;
    slot *s = &t->s[i];
    mbedtls_ssl_init(&s->ssl);
    if (mbedtls_ssl_setup(&s->ssl, &t->conf) != 0) {   /* its buffers: from this instance's arena */
        mbedtls_ssl_free(&s->ssl);
        return -1;
    }
    /* A client verifies this name against the certificate (DNS or IP subjectAltName), and sends
     * it as SNI; without one it does not connect (never an unverified connection). */
    if (t->client && (!t->name[0] || mbedtls_ssl_set_hostname(&s->ssl, t->name) != 0)) {
        mbedtls_ssl_free(&s->ssl);
        return -1;
    }
    s->io = *io;
    s->used = 1;
    s->dir = -1;
    t->vflags = 0;
    t->vrc = 0;
    mbedtls_ssl_set_bio(&s->ssl, s, bio_send, bio_recv, NULL);
    return 0;
}

static int t_handshake(void *ctx, int i)
{
    mcp_tls *t = ctx;
    slot *s = &t->s[i];
    int rc = mbedtls_ssl_handshake(&s->ssl);
    if (rc == 0) { s->dir = -1; return MCP_T_DONE; }
    if (again(s, rc)) return MCP_T_AGAIN;
    t->vrc = rc;
    if (t->client) {
        t->vflags = mbedtls_ssl_get_verify_result(&s->ssl);
        if (t->vflags == (uint32_t)-1) t->vflags = 0;       /* failed before any verification */
    }
    return MCP_T_FAIL;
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

static void t_agreed(void *ctx, int i, const char **version, const char **suite)
{
    slot *s = &((mcp_tls *)ctx)->s[i];
    *version = mbedtls_ssl_get_version(&s->ssl);
    *suite = mbedtls_ssl_get_ciphersuite(&s->ssl);
}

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
    mbedtls_ssl_free(&s->ssl);                          /* back to the arena */
    s->used = 0;
}

static int t_attach(void *ctx) { return attach_task(&((mcp_tls *)ctx)->arena, me()); }
static void t_detach(void *ctx) { detach_task(&((mcp_tls *)ctx)->arena, me(), 0); }

static int register_arena(mcp_arena *a)
{
    int ok;
    reg_lock();
    ok = n_arenas < MAX_ATTACHED;
    if (ok) arenas[n_arenas++] = a;
    reg_unlock();
    return ok ? 0 : -1;
}

static void unregister_arena(mcp_arena *a)
{
    int i;
    reg_lock();
    for (i = 0; i < n_arenas; )
        if (arenas[i] == a) arenas[i] = arenas[--n_arenas];
        else i++;
    reg_unlock();
}

static void set_vectors(mcp_tls *t)
{
    t->t.ctx = t;
    t->t.open = t_open;
    t->t.handshake = t_handshake;
    t->t.recv = t_recv;
    t->t.send = t_send;
    t->t.wants_write = t_wants;
    t->t.agreed = t_agreed;
    t->t.pending = t_pending;
    t->t.shutdown = t_shutdown;
    t->t.close = t_close;
    t->t.attach = t_attach;
    t->t.detach = t_detach;
}

/* What server and client share: the block laid out, the global state up, the arena registered and
 * the calling task attached, mbedTLS's contexts initialised, the DRBG seeded from the system. */
static size_t fits(size_t size, int conns, size_t heap)
{
    size_t need = mcp_tls_size(conns, heap);
    return need && size >= need;
}

/* The block fits (checked by the caller). On a failure after the arena is registered, the
 * caller frees with mcp_tls_free (t->registered says which). */
static const char *setup(mcp_tls *t, int conns, size_t heap)
{
    char *m = (char *)t;
    const char *why;
    if (!heap) heap = MCP_TLS_HEAP;
    memset(t, 0, ALIGN(sizeof *t) + ALIGN((size_t)conns * sizeof(slot)));
    t->conns = conns;
    m += ALIGN(sizeof *t);
    t->s = (slot *)m;
    m += ALIGN((size_t)conns * sizeof(slot));
    mcp_arena_init(&t->arena, m, MCP_TLS_BASE + (size_t)conns * heap + 16);
    if ((why = global_up()) != NULL) return why;
    if (register_arena(&t->arena) || attach_task(&t->arena, me())) {
        unregister_arena(&t->arena);
        detach_task(&t->arena, 0, 1);
        global_down();
        return "TLS: too many instances or tasks, or this task is attached to another instance";
    }
    t->registered = 1;
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_x509_crt_init(&t->cert);
    mbedtls_pk_init(&t->key);
    mbedtls_entropy_init(&t->ent);
    mbedtls_ctr_drbg_init(&t->drbg);
    if (mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->ent, (const unsigned char *)"aros-mcp tls", 12))
        return "TLS: no entropy source (entropy.resource): refused, not weakened";
    return NULL;
}

const char *mcp_tls_init(void *mem, size_t size, int conns, size_t heap,
                         const char *cert_pem, const char *key_pem, mcp_tls **out)
{
    mcp_tls *t = mem;
    const char *why;
    if (!fits(size, conns, heap)) return "TLS: invalid number of connections, or block too small";
    if ((why = setup(t, conns, heap)) != NULL && !t->registered) return why;
    if (why) ;                              /* registered: freed below */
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
    detach_task(&t->arena, me(), 0);        /* the loop's task attaches itself when it runs */
    if (why) {
        mcp_tls_free(t);
        return why;
    }
    set_vectors(t);
    *out = t;
    return NULL;
}

/* ---- T4: a client ---- */
const char *mcp_tls_client_init(void *mem, size_t size, size_t heap, const char *ca_pem, mcp_tls **out)
{
    mcp_tls *t = mem;
    const char *why;
    int bad = 0;
    if (!fits(size, 1, heap)) return "TLS: block too small";
    if ((why = setup(t, 1, heap)) != NULL && !t->registered) return why;
    if (why) ;                              /* registered: freed below */
    else if (!ca_pem || (bad = mbedtls_x509_crt_parse(&t->cert, (const unsigned char *)ca_pem, strlen(ca_pem) + 1)) != 0)
        why = bad > 0 ? "TLS: a certificate of the trusted authorities is not valid"
                      : "TLS: the trusted authorities are not PEM certificates";
    else if (mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT))
        why = "TLS: configuration refused";
    else {
        mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
        mbedtls_ssl_conf_min_tls_version(&t->conf, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);  /* never optional */
        mbedtls_ssl_conf_ca_chain(&t->conf, &t->cert, NULL);
    }
    if (why) {
        mcp_tls_free(t);
        return why;
    }
    t->client = 1;                          /* the creating task stays attached until the free */
    set_vectors(t);
    *out = t;
    return NULL;
}

int mcp_tls_client_name(mcp_tls *t, const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (!t->client || !n || n >= sizeof t->name) return -1;
    memcpy(t->name, name, n + 1);
    return 0;
}

uint32_t mcp_tls_client_flags(mcp_tls *t) { return t->vflags; }

const char *mcp_tls_client_why(mcp_tls *t)
{
    uint32_t f = t->vflags;
    if (f & MBEDTLS_X509_BADCERT_CN_MISMATCH) return "TLS: the certificate does not name the server";
    if (f & MBEDTLS_X509_BADCERT_NOT_TRUSTED) return "TLS: the certificate is not from a trusted authority";
    if (f & MBEDTLS_X509_BADCERT_EXPIRED) return "TLS: the certificate has expired";
    if (f & MBEDTLS_X509_BADCERT_FUTURE) return "TLS: the certificate is not valid yet (is the clock right?)";
    if (f) return "TLS: the certificate was refused";
    if (t->vrc) return "TLS: the handshake failed before the certificate (not a TLS server, or nothing in common)";
    return NULL;
}

const mcp_transport *mcp_tls_transport(mcp_tls *t) { return &t->t; }
size_t mcp_tls_in_use(mcp_tls *t) { return t->arena.used; }
size_t mcp_tls_peak(mcp_tls *t) { return t->arena.peak; }
unsigned long mcp_tls_refused(mcp_tls *t) { return t->arena.fails; }
void mcp_tls_counts(mcp_tls *t, unsigned long *allocs, unsigned long *steps)
{
    *allocs = t->arena.allocs;
    *steps = t->arena.steps;
}

void mcp_tls_free(mcp_tls *t)
{
    int i;
    if (!t->registered) return;
    for (i = 0; i < t->conns; i++) t_close(t, i);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->cert);
    mbedtls_pk_free(&t->key);
    mbedtls_ctr_drbg_free(&t->drbg);
    mbedtls_entropy_free(&t->ent);
    unregister_arena(&t->arena);
    detach_task(&t->arena, 0, 1);
    t->registered = 0;
    global_down();
}
