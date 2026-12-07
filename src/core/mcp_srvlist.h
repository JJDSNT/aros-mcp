/* mcp_srvlist - one bounded list of MCP servers known from several origins (ISSUE-0024 O7).
 * Platform-neutral and generic: the caller names its origins (for instance "engine", "discovered",
 * "attached") and adds what each knows; entries that are the same endpoint become one row that
 * keeps every origin, its name there and its status there. Nothing is contacted, nothing is
 * allocated: the caller owns the rows.
 *
 *   mcp_srvlist_init(&l, rows, cap, tags, ntags);
 *   mcp_srvlist_clear(&l);                       before each rebuild
 *   mcp_srvlist_add(&l, origin, name, url, status);
 *   mcp_srvlist_add_found(&l, origin, &disc_item, status);
 *   mcp_srvlist_finish(&l);                      flags name clashes; rows sorted by first name
 *
 * Identity: a normalized URL, scheme://host:port/path (host lowercased, no trailing dot, default
 * port written out, no query or fragment, no user info). A discovered endpoint has two keys, its
 * address and its announced host, so that a configured https://arosbox.local:8765/mcp and the
 * discovered 192.168.166.2 announcing arosbox.local are one row. An entry without a URL (a local
 * stdio server, an attachment known only by name) is keyed by origin and name and merges with
 * nothing else. Names are never used to merge: two origins that use one name for two endpoints
 * are both shown, flagged MCP_SL_CLASH, never resolved silently. One origin's two names for one
 * URL (two registrations of an endpoint, with two credentials say) are two rows; another origin's
 * entry for that URL joins the first of them.
 *
 * No field may hold a credential: the caller passes a URL without user info (one with user info is
 * refused) and never headers. */
#ifndef MCP_SRVLIST_H
#define MCP_SRVLIST_H
#include <stddef.h>
#include "mcp_disc.h"

#define MCP_SL_ORIGINS 8
#define MCP_SL_URL 192
#define MCP_SL_NAME 64
#define MCP_SL_STATUS 64

enum { MCP_SL_CLASH = 1 };

typedef struct {
    char key[MCP_SL_URL];           /* the first key: the URL shown */
    char key2[MCP_SL_URL];          /* a discovered endpoint's host form, or empty */
    unsigned origins;               /* bit per origin */
    char name[MCP_SL_ORIGINS][MCP_SL_NAME];
    char status[MCP_SL_ORIGINS][MCP_SL_STATUS];
    int flags;
    int url;                        /* the key is a URL (not origin and name) */
} mcp_sl_row;

typedef struct {
    mcp_sl_row *rows;
    int cap, count, ntags;
    const char *const *tags;
    unsigned long dropped, refused; /* rows that did not fit; URLs refused */
} mcp_srvlist;

void mcp_srvlist_init(mcp_srvlist *l, mcp_sl_row *rows, int cap, const char *const *tags, int ntags);
void mcp_srvlist_clear(mcp_srvlist *l);
/* url NULL or empty: keyed by origin and name. 0 added or merged, -1 refused (bad origin, bad URL,
 * user info, no name and no URL), 1 dropped (full). */
int mcp_srvlist_add(mcp_srvlist *l, int origin, const char *name, const char *url, const char *status);
int mcp_srvlist_add_found(mcp_srvlist *l, int origin, const mcp_disc_item *it, const char *status);
void mcp_srvlist_finish(mcp_srvlist *l);
/* One line for a row: "name: origin status, origin status - URL [name clash]". */
void mcp_srvlist_label(const mcp_srvlist *l, const mcp_sl_row *r, char *buf, size_t n);
/* scheme://host:port/path from an http or https URL; 0, or -1 when not usable. */
int mcp_url_norm(const char *url, char *out, size_t n);
#endif
