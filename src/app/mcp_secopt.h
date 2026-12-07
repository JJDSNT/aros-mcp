/* mcp_secopt - the security options mcpserver and ardamcp share (ISSUE-0010, ISSUE-0027).
 *
 * One parser and one policy for where an endpoint listens and how it is protected, so that every
 * program over mcp.library (or the linked loop) states it the same way:
 *
 *   LISTEN a.b.c.d  PORT n  HOST name  PUBLISH name  PLAIN  TOKENFILE file  PLAINAUTH  LABPLAIN
 *   TLSCERT file  TLSKEY file  HANDSHAKEMS n
 *
 * The policy (ISSUE-0010): plaintext HTTP is allowed on loopback (127.0.0.0/8, the default). Off
 * loopback an endpoint needs TLS, or LABPLAIN, an explicit lab option distinct from LISTEN. The
 * authentication policy is unchanged and stays the library's (ADR 015): a token is refused over
 * plaintext unless PLAINAUTH, on loopback or off it. PLAIN still governs only the announcement of a
 * plaintext endpoint. Not ABI: a program-side module (ISSUE-0030 may move the policy).
 *
 * The pure part (address, policy) builds on the host for its tests; the rest is AROS only. */
#ifndef MCP_SECOPT_H
#define MCP_SECOPT_H

#define MCP_SECOPT_TEMPLATE "LISTEN/K,PORT/K/N,HOST/K,PUBLISH/K,PLAIN/S,TOKENFILE/K,PLAINAUTH/S,LABPLAIN/S,TLSCERT/K,TLSKEY/K,HANDSHAKEMS/K/N"
enum { SO_LISTEN, SO_PORT, SO_HOST, SO_PUBLISH, SO_PLAIN, SO_TOKENFILE, SO_PLAINAUTH, SO_LABPLAIN,
       SO_TLSCERT, SO_TLSKEY, SO_HANDSHAKEMS, SO_COUNT };
#define MCP_SECOPT_TOKEN_CAP 258

/* "a.b.c.d" to a host-order address; 0, or -1 if malformed. */
int mcp_secopt_addr(const char *s, unsigned long *addr);
int mcp_secopt_loopback(unsigned long addr);
/* NULL when allowed, else the reason. tls: a certificate is given. */
const char *mcp_secopt_policy(unsigned long addr, int tls, int labplain);
/* The token file's first line, its end of line and trailing blanks dropped, in place; its length. */
int mcp_secopt_token_line(char *buf);

#ifdef __AROS__
#include <exec/types.h>
#include <utility/tagitem.h>
struct mcp_secopt {
    unsigned long addr;
    long port;
    char *crt, *key;                        /* AllocVec'd PEMs, or NULL; freed by done */
    char token[MCP_SECOPT_TOKEN_CAP];       /* empty when none; wiped by done */
    const IPTR *a;                          /* the SO_COUNT arguments */
};
/* Reads a[SO_*] (ReadArgs' array from MCP_SECOPT_TEMPLATE): the address, the port, the policy, the
 * PEM files and the token file. NULL, or the reason not to start. Never prints the token. */
const char *mcp_secopt_read(struct mcp_secopt *s, const IPTR *a, long defport);
#define MCP_SECOPT_TAGS 14
/* The endpoint's tags for all of it (mcp.library), ending in TAG_DONE: chain with TAG_MORE. */
void mcp_secopt_tags(const struct mcp_secopt *s, struct TagItem t[MCP_SECOPT_TAGS]);
/* Frees the PEMs and wipes the token (volatile stores). Call once the endpoint is created. */
void mcp_secopt_done(struct mcp_secopt *s);
#endif
#endif
