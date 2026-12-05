/* Private to this repository: what the tests and the programs of this project call in
 * mcp.library. Not a public header; vectors and numbers change without notice. */
#ifndef MCPLIB_PRIV_H
#define MCPLIB_PRIV_H
#include <aros/libcall.h>

/* Query(what): counts since the library was loaded. */
#define MCPQ_OPENS    1
#define MCPQ_CLOSES   2
#define MCPQ_REFUSED  3             /* expunges refused because something held the library */
#define MCPQ_HOLDS    4             /* internal references now */
#define MCPQ_REVISION 5

#define McpQuery(base, what) \
    AROS_LC1(IPTR, Query, AROS_LCA(ULONG, (what), D0), struct Library *, (base), 5, Mcp)
#endif
