/* Private to this repository: what the tests and the programs of this project call in
 * mcp.library. Not a public header; vectors, tags and numbers change without notice. */
#ifndef MCPLIB_PRIV_H
#define MCPLIB_PRIV_H
#include <exec/types.h>
#include <utility/tagitem.h>
#include <aros/libcall.h>

/* Query(what): counts since the library was loaded. */
#define MCPQ_OPENS     1
#define MCPQ_CLOSES    2
#define MCPQ_REFUSED   3            /* expunges refused because something held the library */
#define MCPQ_HOLDS     4            /* internal references now: endpoints not disposed */
#define MCPQ_REVISION  5
#define MCPQ_ENDPOINTS 6            /* endpoints created since loaded */

/* EpCreate tags. Every bound has the default profile's value unless given; the small
 * profile is a starting point for small machines. The endpoint's memory is one block
 * sized from these at creation, by the library; nothing of the library's is allocated
 * later. The strings are the caller's and must stay until EpDispose. */
#define MCPA_Base          (TAG_USER + 0x4d00)
#define MCPA_Small         (MCPA_Base + 1)   /* BOOL: start from the small profile */
#define MCPA_Conns         (MCPA_Base + 2)
#define MCPA_Workers       (MCPA_Base + 3)
#define MCPA_MaxSync       (MCPA_Base + 4)
#define MCPA_Head          (MCPA_Base + 5)
#define MCPA_Body          (MCPA_Base + 6)
#define MCPA_Out           (MCPA_Base + 7)
#define MCPA_Nodes         (MCPA_Base + 8)
#define MCPA_Stack         (MCPA_Base + 9)
#define MCPA_Address       (MCPA_Base + 10)  /* IPv4, host order; default loopback */
#define MCPA_Port          (MCPA_Base + 11)  /* default 8765 */
#define MCPA_HostName      (MCPA_Base + 12)  /* one more name accepted in Host */
#define MCPA_ReadMs        (MCPA_Base + 13)
#define MCPA_RunMs         (MCPA_Base + 14)
#define MCPA_WriteMs       (MCPA_Base + 15)
#define MCPA_Rate          (MCPA_Base + 16)
#define MCPA_Burst         (MCPA_Base + 17)
#define MCPA_Name          (MCPA_Base + 18)
#define MCPA_Version       (MCPA_Base + 19)
#define MCPA_Instructions  (MCPA_Base + 20)
#define MCPA_MaxTools      (MCPA_Base + 21)  /* default 4 */
#define MCPA_SchemaNodes   (MCPA_Base + 22)  /* for all tools' schemas; default 32 a tool */
#define MCPA_Error         (MCPA_Base + 23)  /* CONST_STRPTR *: why not, static text */

/* EpAddTool tags; the function runs in one of the endpoint's workers, never in the
 * caller's task, and its code must stay loaded until EpStop has returned. */
#define MCPT_Name          (MCPA_Base + 40)
#define MCPT_Title         (MCPA_Base + 41)
#define MCPT_Description   (MCPA_Base + 42)
#define MCPT_Schema        (MCPA_Base + 43)
#define MCPT_ReadOnly      (MCPA_Base + 44)
#define MCPT_Exposed       (MCPA_Base + 45)
#define MCPT_Function      (MCPA_Base + 46)  /* mcp_tool_fn */
#define MCPT_UserData      (MCPA_Base + 47)
#define MCPT_SchemaNodes   (MCPA_Base + 48)  /* of the endpoint's; default 32 */

/* EpQuery(ep, what) */
#define MCPE_STATE     1            /* MCPS_ below */
#define MCPE_ACCEPTED  2
#define MCPE_DONE      3
#define MCPE_CANCELLED 4
#define MCPE_TIMEOUT   5
#define MCPE_REFUSED   6
#define MCPE_GONE      7
#define MCPE_BLOCK     8            /* bytes of the endpoint's block */
#define MCPE_RESULT    9            /* the loop's result once stopped: 0, -1, -2 */

#define MCPS_CREATED  0
#define MCPS_RUNNING  2
#define MCPS_STOPPED  3             /* or failed to start; may be started again */

#define McpQuery(base, what) \
    AROS_LC1(IPTR, Query, AROS_LCA(ULONG, (what), D0), struct Library *, (base), 5, Mcp)

#ifdef MCP_VIA_LIB
/* A program that goes through the library: the core's few calls a tool makes become
 * vectors; types come from the core headers, and nothing of the core is linked. */
#include "../core/mcp_server.h"
extern struct Library *McpLibBase;
#define McpEpCreate(tags) \
    AROS_LC1(APTR, EpCreate, AROS_LCA(struct TagItem *, (tags), A0), struct Library *, McpLibBase, 6, Mcp)
#define McpEpAddTool(ep, tags) \
    AROS_LC2(CONST_STRPTR, EpAddTool, AROS_LCA(APTR, (ep), A0), AROS_LCA(struct TagItem *, (tags), A1), \
             struct Library *, McpLibBase, 7, Mcp)
#define McpEpStart(ep) \
    AROS_LC1(CONST_STRPTR, EpStart, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 8, Mcp)
#define McpEpStop(ep) \
    AROS_LC1(LONG, EpStop, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 9, Mcp)
#define McpEpDispose(ep) \
    AROS_LC1(LONG, EpDispose, AROS_LCA(APTR, (ep), A0), struct Library *, McpLibBase, 10, Mcp)
#define McpEpQuery(ep, what) \
    AROS_LC2(IPTR, EpQuery, AROS_LCA(APTR, (ep), A0), AROS_LCA(ULONG, (what), D0), \
             struct Library *, McpLibBase, 11, Mcp)

#define mcp_w_obj(w) AROS_LC1NR(void, WObj, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 12, Mcp)
#define mcp_w_obj_end(w) AROS_LC1NR(void, WObjEnd, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 13, Mcp)
#define mcp_w_arr(w) AROS_LC1NR(void, WArr, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 14, Mcp)
#define mcp_w_arr_end(w) AROS_LC1NR(void, WArrEnd, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 15, Mcp)
#define mcp_w_key(w, k) AROS_LC2NR(void, WKey, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (k), A1), \
                                   struct Library *, McpLibBase, 16, Mcp)
#define mcp_w_str(w, s, n) AROS_LC3NR(void, WStr, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                      AROS_LCA(ULONG, (n), D0), struct Library *, McpLibBase, 17, Mcp)
#define mcp_w_cstr(w, s) AROS_LC2NR(void, WCstr, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                    struct Library *, McpLibBase, 18, Mcp)
#define mcp_w_latin1(w, s, n) AROS_LC3NR(void, WLatin1, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const char *, (s), A1), \
                                         AROS_LCA(ULONG, (n), D0), struct Library *, McpLibBase, 19, Mcp)
#define mcp_w_int(w, v) do { int64_t v_ = (v); \
    AROS_LC2NR(void, WInt, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(const int64_t *, &v_, A1), \
               struct Library *, McpLibBase, 20, Mcp); } while (0)
#define mcp_w_bool(w, v) AROS_LC2NR(void, WBool, AROS_LCA(mcp_writer *, (w), A0), AROS_LCA(LONG, (v), D0), \
                                    struct Library *, McpLibBase, 21, Mcp)
#define mcp_w_null(w) AROS_LC1NR(void, WNull, AROS_LCA(mcp_writer *, (w), A0), struct Library *, McpLibBase, 22, Mcp)
#define mcp_json_get(d, o, k) AROS_LC3(LONG, JGet, AROS_LCA(const mcp_doc *, (d), A0), AROS_LCA(LONG, (o), D0), \
                                       AROS_LCA(const char *, (k), A1), struct Library *, McpLibBase, 23, Mcp)
#define mcp_json_int(d, n, out) AROS_LC3(LONG, JInt, AROS_LCA(const mcp_doc *, (d), A0), AROS_LCA(LONG, (n), D0), \
                                         AROS_LCA(int64_t *, (out), A1), struct Library *, McpLibBase, 24, Mcp)
#define mcp_json_str_copy(d, n, b, c) AROS_LC4(LONG, JStrCopy, AROS_LCA(const mcp_doc *, (d), A0), \
                                               AROS_LCA(LONG, (n), D0), AROS_LCA(char *, (b), A1), \
                                               AROS_LCA(ULONG, (c), D1), struct Library *, McpLibBase, 25, Mcp)
#endif
#endif
