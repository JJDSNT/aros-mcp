/* mcp_secopt - see mcp_secopt.h. */
#include "mcp_secopt.h"
#include <stdio.h>
#include <string.h>

int mcp_secopt_addr(const char *s, unsigned long *addr)
{
    unsigned v[4];
    char end;
    if (!s || sscanf(s, "%u.%u.%u.%u%c", &v[0], &v[1], &v[2], &v[3], &end) != 4 ||
        v[0] > 255 || v[1] > 255 || v[2] > 255 || v[3] > 255)
        return -1;
    *addr = (unsigned long)v[0] << 24 | (unsigned long)v[1] << 16 | v[2] << 8 | v[3];
    return 0;
}

int mcp_secopt_loopback(unsigned long addr) { return (addr >> 24) == 127; }

const char *mcp_secopt_policy(unsigned long addr, int tls, int labplain)
{
    if (tls || labplain || mcp_secopt_loopback(addr)) return NULL;
    return "plaintext HTTP off loopback: give TLSCERT and TLSKEY, or LABPLAIN on a lab bench";
}

int mcp_secopt_token_line(char *b)
{
    int n;
    for (n = 0; b[n] && b[n] != '\n' && b[n] != '\r'; n++) ;
    b[n] = 0;
    while (n > 0 && (b[n - 1] == ' ' || b[n - 1] == '\t')) b[--n] = 0;
    return n;
}

#ifdef __AROS__
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "../lib/mcplib_priv.h"                /* the MCPA_ tags only */

/* A PEM file, whole and NUL-terminated, at most 16 KB; FreeVec it. */
static char *pem(const char *path)
{
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    char *b = NULL;
    LONG n;
    if (!f) return NULL;
    if ((b = AllocVec(16385, MEMF_ANY)) && (n = Read(f, b, 16384)) > 0 && n < 16384) b[n] = 0;
    else if (b) { FreeVec(b); b = NULL; }
    Close(f);
    return b;
}

/* ADR 015: the file's first line; DOS Read, no stdio buffer left holding a copy. */
static int token_file(const char *path, char out[MCP_SECOPT_TOKEN_CAP])
{
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    LONG n;
    if (!f) return -1;
    n = Read(f, out, MCP_SECOPT_TOKEN_CAP - 1);
    Close(f);
    if (n <= 0) return -1;
    out[n] = 0;
    return mcp_secopt_token_line(out) > 0 ? 0 : -1;
}

const char *mcp_secopt_read(struct mcp_secopt *s, const IPTR *a, long defport)
{
    const char *why;
    memset(s, 0, sizeof *s);
    s->a = a;
    s->addr = 0x7f000001UL;
    s->port = a[SO_PORT] ? *(LONG *)a[SO_PORT] : defport;
    if (a[SO_LISTEN] && mcp_secopt_addr((const char *)a[SO_LISTEN], &s->addr)) return "bad LISTEN address";
    if (s->port < 1 || s->port > 65535) return "bad PORT";
    if (!a[SO_TLSCERT] != !a[SO_TLSKEY]) return "TLSCERT and TLSKEY go together";
    if ((why = mcp_secopt_policy(s->addr, a[SO_TLSCERT] != 0, a[SO_LABPLAIN] != 0))) return why;
    if (a[SO_TLSCERT]) {
        s->crt = pem((const char *)a[SO_TLSCERT]);
        s->key = pem((const char *)a[SO_TLSKEY]);
        if (!s->crt || !s->key) return "TLSCERT and TLSKEY: readable PEM files, at most 16 KB";
    }
    if (a[SO_TOKENFILE] && token_file((const char *)a[SO_TOKENFILE], s->token)) return "TOKENFILE: not readable, or empty";
    return NULL;
}

void mcp_secopt_tags(const struct mcp_secopt *s, struct TagItem t[MCP_SECOPT_TAGS])
{
    const IPTR *a = s->a;
    int i = 0;
#define TAG(c, tag, v) do { t[i].ti_Tag = (c) ? (tag) : TAG_IGNORE; t[i].ti_Data = (IPTR)(v); i++; } while (0)
    TAG(1, MCPA_Address, s->addr);
    TAG(1, MCPA_Port, s->port);
    TAG(a[SO_HOST], MCPA_HostName, a[SO_HOST]);
    TAG(a[SO_PUBLISH], MCPA_Publish, a[SO_PUBLISH]);
    TAG(1, MCPA_PublishPlain, a[SO_PLAIN] ? TRUE : FALSE);
    TAG(s->crt, MCPA_TlsCert, s->crt);
    TAG(s->key, MCPA_TlsKey, s->key);
    TAG(1, MCPA_HandshakeMs, a[SO_HANDSHAKEMS] ? *(LONG *)a[SO_HANDSHAKEMS] : 10000);
    TAG(s->token[0], MCPA_AuthToken, s->token);
    TAG(1, MCPA_AuthPlain, a[SO_PLAINAUTH] ? TRUE : FALSE);
#undef TAG
    t[i].ti_Tag = TAG_DONE;
    t[i].ti_Data = 0;
}

void mcp_secopt_done(struct mcp_secopt *s)
{
    volatile char *v = s->token;
    int n = MCP_SECOPT_TOKEN_CAP;
    if (s->crt) FreeVec(s->crt);
    if (s->key) {                           /* a private key: wiped before it is freed */
        volatile char *k = s->key;
        while (*k) *k++ = 0;
        FreeVec(s->key);
    }
    s->crt = s->key = NULL;
    while (n--) *v++ = 0;
}
#endif
