/* mcp_srvcfg - the MCP servers a front end manages itself, persisted without secrets (ISSUE-0024 O8).
 * Platform-neutral and generic: nothing about OpenCode or any engine. A front end keeps the servers
 * it added (by hand, or picked from discovery) here, saves them as text (on AROS in ENV: and
 * ENVARC:) and re-applies them to whatever consumes them. Nothing is allocated: the caller owns the
 * entries.
 *
 * An entry is a name, a URL, an optional token file and where it came from:
 *   - name: 1 to 31 of A-Z a-z 0-9 _ - (the key the front end registers it under);
 *   - url: http or https, as mcp_url_norm accepts it (no user info); plaintext http only for an
 *     entry made by hand (MCP_SC_MANUAL): a discovered endpoint is https by the draft;
 *   - tokenfile: the path of a file holding a bearer token, or empty. The token itself is never
 *     stored here, never formatted, never logged: mcp_srvcfg_token reads it when it is needed.
 *
 * An entry also says how it is reached (O8(b)): direct (the consumer dials it, the default) or bridged
 * (a bridge on this machine dials it for the consumer).
 *
 * The text form, one entry per line after a version line:
 *   # comment
 *   mcp-servers 1
 *   name<TAB>url<TAB>tokenfile<TAB>manual|found
 *   mcp-servers 2
 *   name<TAB>url<TAB>tokenfile<TAB>manual|found<TAB>direct|bridge
 * Version 2 is written only when some entry is bridged, so that a file of direct entries stays
 * readable by a front end that knows version 1; both are read. A line that does not validate is
 * refused and counted, never half kept. */
#ifndef MCP_SRVCFG_H
#define MCP_SRVCFG_H
#include <stddef.h>

#define MCP_SC_NAME 32
#define MCP_SC_URL 192
#define MCP_SC_PATH 128
#define MCP_SC_TOKEN 512                /* the longest token mcp_srvcfg_token reads */

enum { MCP_SC_MANUAL = 0, MCP_SC_FOUND = 1 };
enum { MCP_SC_DIRECT = 0, MCP_SC_BRIDGE = 1 };

typedef struct {
    char name[MCP_SC_NAME];
    char url[MCP_SC_URL];               /* as given (validated); compare with mcp_url_norm */
    char tokenfile[MCP_SC_PATH];        /* empty: no token */
    int origin;                         /* MCP_SC_MANUAL or MCP_SC_FOUND */
    int access;                         /* MCP_SC_DIRECT or MCP_SC_BRIDGE */
} mcp_sc_entry;

typedef struct {
    mcp_sc_entry *e;
    int cap, count;
    unsigned long refused;              /* lines or calls refused since init */
} mcp_srvcfg;

void mcp_srvcfg_init(mcp_srvcfg *c, mcp_sc_entry *e, int cap);
/* Replaces the entries with those of text (not NUL-terminated: len bytes). The number kept, or -1
 * when the version line is missing or another version (nothing kept). */
int mcp_srvcfg_parse(mcp_srvcfg *c, const char *text, size_t len);
/* The text form into out; its length, or 0 when it does not fit (out then empty). */
size_t mcp_srvcfg_format(const mcp_srvcfg *c, char *out, size_t n);
/* Adds or replaces (by name). 0, -1 refused (see above), 1 full. */
int mcp_srvcfg_set(mcp_srvcfg *c, const char *name, const char *url, const char *tokenfile, int origin);
/* The same with how it is reached (mcp_srvcfg_set: direct). */
int mcp_srvcfg_set_access(mcp_srvcfg *c, const char *name, const char *url, const char *tokenfile, int origin, int access);
int mcp_srvcfg_remove(mcp_srvcfg *c, const char *name);   /* 0, or -1 when not there */
const mcp_sc_entry *mcp_srvcfg_find(const mcp_srvcfg *c, const char *name);
int mcp_sc_name_ok(const char *name);
/* A usable name from a discovered instance's name ("AROS O8" -> "AROS-O8"); "" when none is left. */
void mcp_sc_name_from(const char *instance, char *out, size_t n);
/* Reads the token from path into buf: trimmed, printable ASCII only, 1 to n-1 bytes. 0, or -1 (no
 * file, empty, too long, a control byte); buf is cleared on failure. The caller clears it after use. */
int mcp_srvcfg_token(const char *path, char *buf, size_t n);
#endif
