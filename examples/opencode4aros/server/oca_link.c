/* oca_link - see oca_link.h. */
#include "oca_link.h"
#include "oc_ws.h"
#include <curl/curl.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __AROS__
#include <proto/dos.h>
#include <dos/dos.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

int oca_link_global(const char **why)
{
    unsigned char probe[16];
    if (RAND_bytes(probe, (int)sizeof probe) != 1) {
        *why = "no entropy source: OpenSSL cannot make random bytes, so no WebSocket key (entropy.resource missing?)";
        return -1;
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) { *why = "libcurl did not initialise"; return -1; }
    return 0;
}

int oca_link_open(oca_link *l, const char *base, const char *name, const char *dir, const char *password, const char *cafile,
                  size_t max_message, int queue, void (*wake)(void *), void *ctx)
{
    const char *query[] = { "name", name, dir && *dir ? "location[directory]" : NULL, dir, NULL };
    oc_ws_cfg cfg;
    char *url = oc_ws_url(base, "api/experimental/client-mcp", query);
    memset(l, 0, sizeof *l);
    if (!url) { snprintf(l->why, sizeof l->why, "bad engine address"); return -1; }
    memset(&cfg, 0, sizeof cfg);
    cfg.url = url;
    cfg.user = "opencode";
    cfg.password = password && *password ? password : NULL;
    cfg.cafile = cafile && *cafile ? cafile : NULL;
    cfg.queue = queue;
    cfg.max_message = max_message;
    cfg.close_normal = 1;           /* a text socket: close 1000 */
    cfg.connect_timeout_ms = 10000;
    cfg.notify = wake;
    cfg.notify_ctx = ctx;
    l->ws = oc_ws_open(&cfg);       /* copies the strings */
    free(url);
    if (!l->ws) { snprintf(l->why, sizeof l->why, "no memory for the WebSocket"); return -1; }
    return 0;
}

typedef struct { char b[2048]; size_t n; int over; } pair_buf;

static size_t pair_body(char *p, size_t size, size_t nmemb, void *ud)
{
    pair_buf *pb = ud;
    size_t n = size * nmemb;
    if (pb->n + n >= sizeof pb->b) { pb->over = 1; return 0; }     /* bounded: more is refused */
    memcpy(pb->b + pb->n, p, n);
    pb->n += n;
    pb->b[pb->n] = 0;
    return n;
}

static int code_ok(const char *c)
{
    size_t n;
    for (n = 0; c[n]; n++)
        if (n >= 128 || !((c[n] >= 'a' && c[n] <= 'z') || (c[n] >= 'A' && c[n] <= 'Z') || (c[n] >= '0' && c[n] <= '9') ||
                          c[n] == '-' || c[n] == '_'))
            return 0;
    return n >= 8;
}

int oca_link_pair(const char *base, const char *code, const char *cafile, char *token, size_t cap, char *why, size_t whycap)
{
    CURL *c;
    CURLcode rc;
    struct curl_slist *h = NULL;
    static pair_buf pb;             /* one redemption at a time, at start */
    char url[512];
    const char *t, *e;
    long status = 0;
    size_t n, k;
    *token = 0;
    if (!code || !code_ok(code)) { snprintf(why, whycap, "pairing: the code is malformed (8 to 128 of A-Z a-z 0-9 - _)"); return -1; }
    n = strlen(base);
    while (n && base[n - 1] == '/') n--;
    if (n + strlen(code) + 16 >= sizeof url) { snprintf(why, whycap, "pairing: the engine's address is too long"); return -1; }
    snprintf(url, sizeof url, "%.*s/auth/connect/%s", (int)n, base, code);
    memset(&pb, 0, sizeof pb);
    if (!(c = curl_easy_init())) { snprintf(why, whycap, "pairing: no memory"); return -1; }
    h = curl_slist_append(h, "Accept: application/json");
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 15000L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, pair_body);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &pb);
    if (cafile && *cafile) curl_easy_setopt(c, CURLOPT_CAINFO, cafile);
    rc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(h);
    curl_easy_cleanup(c);
    memset(url, 0, sizeof url);     /* the code goes with it */
    if (rc != CURLE_OK && !pb.over) { snprintf(why, whycap, "pairing: %s", curl_easy_strerror(rc)); return -1; }
    if (status != 200) {
        snprintf(why, whycap, status == 401 || status == 403 || status == 404 ?
                 "pairing: the engine refused the code (HTTP %ld: expired, already used, or wrong)" : "pairing: HTTP %ld", status);
        return -1;
    }
    /* {"token":"..."}: the value up to the next quote, printable, no escapes expected */
    t = pb.over ? NULL : strstr(pb.b, "\"token\"");
    if (t) t = strchr(t + 7, ':');
    if (t) { t++; while (*t == ' ') t++; }
    if (!t || *t != '"') { snprintf(why, whycap, "pairing: the engine's answer had no token"); memset(&pb, 0, sizeof pb); return -1; }
    t++;
    e = strchr(t, '"');
    k = e ? (size_t)(e - t) : 0;
    for (n = 0; n < k; n++)
        if ((unsigned char)t[n] < 0x21 || (unsigned char)t[n] > 0x7E || t[n] == '\\') k = 0;
    if (k < 8 || k >= cap) { snprintf(why, whycap, "pairing: the engine's token is malformed or too long"); memset(&pb, 0, sizeof pb); return -1; }
    memcpy(token, t, k);
    token[k] = 0;
    memset(&pb, 0, sizeof pb);
    return 0;
}

int oca_cred_read(const char *path, char *buf, size_t cap, char *why, size_t whycap)
{
    FILE *f = path ? fopen(path, "r") : NULL;
    size_t n, i;
    *buf = 0;
    if (!f) { snprintf(why, whycap, "credential file: not readable"); return -1; }
    setvbuf(f, NULL, _IONBF, 0);                /* no copy of the credential left in stdio's buffer */
    if (!fgets(buf, (int)cap, f)) buf[0] = 0;
    fclose(f);
    n = strcspn(buf, "\r\n");
    if (n == strlen(buf) && n == cap - 1) { memset(buf, 0, cap); snprintf(why, whycap, "credential file: the value is too long"); return -1; }
    buf[n] = 0;
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)buf[i] < 0x20 || buf[i] == 0x7F) { memset(buf, 0, cap); snprintf(why, whycap, "credential file: a control character"); return -1; }
    if (!n) { snprintf(why, whycap, "credential file: empty"); return -1; }
    return 0;
}

int oca_cred_write(const char *path, const char *value, char *why, size_t whycap)
{
    size_t n = strlen(value);
    int ok;
#ifdef __AROS__
    FILE *f = fopen(path, "w");
    if (!f) { snprintf(why, whycap, "credential file: cannot write it"); return -1; }
    setvbuf(f, NULL, _IONBF, 0);
    ok = fwrite(value, 1, n, f) == n && fputc('\n', f) != EOF;
    ok = fclose(f) == 0 && ok;
    SetProtection((CONST_STRPTR)path, FIBF_EXECUTE);    /* owner RWD, no group or other bits */
#else
    int fd;
    unlink(path);                   /* a fresh file with mode 0600, not an old one's mode */
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) { snprintf(why, whycap, "credential file: cannot write it"); return -1; }
    ok = write(fd, value, n) == (ssize_t)n && write(fd, "\n", 1) == 1;
    ok = close(fd) == 0 && ok;
#endif
    if (!ok) { snprintf(why, whycap, "credential file: the write failed"); return -1; }
    return 0;
}

int oca_link_send(oca_link *l, const char *text, size_t n)
{
    return l->ws && oc_ws_send(l->ws, OC_WS_TEXT, text, n) == 0 ? 0 : -1;
}

int oca_link_next(oca_link *l, const char **msg, size_t *n)
{
    oc_ws_msg *m;
    if (l->held) { oc_ws_msg_free(l->held); l->held = NULL; }
    if (!l->ws) return -1;
    if (!l->open && oc_ws_state(l->ws) == OC_WS_OPEN) l->open = 1;
    for (;;) {
        if (!(m = oc_ws_take(l->ws))) return 0;
        if (m->kind == OC_WS_TEXT) { l->held = m; *msg = m->data; *n = m->len; return 1; }
        if (m->kind == OC_WS_BINARY) { oc_ws_msg_free(m); continue; }   /* not MCP: ignored */
        l->status = oc_ws_http_status(l->ws);
        snprintf(l->why, sizeof l->why, "%s", m->kind == OC_WS_CLOSED ? (m->len ? m->data : "closed by the engine") : m->data);
        oc_ws_msg_free(m);
        return -1;
    }
}

void oca_link_close(oca_link *l)
{
    if (l->held) { oc_ws_msg_free(l->held); l->held = NULL; }
    if (l->ws) { oc_ws_free(l->ws); l->ws = NULL; }
    l->open = 0;
}
