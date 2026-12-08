/* Private stage C API. The stage B vectors and layout remain unchanged. */
#ifndef MCPLIB_HUB_H
#define MCPLIB_HUB_H
#include "mcplib_priv.h"
#include "../net/mcp_hub.h"

#define MCPQ_MANAGED      15
#define MCPW_MANAGED      64
#define MCPH_Wake         (MCPA_Base + 120) /* caller-owned signal, as MCPA_AsyncWake */
#define MCPH_Servers      (MCPA_Base + 121) /* 1..8, default 4 */
#define MCPH_Workers      (MCPA_Base + 122) /* 2..4, default 2 */
#define MCPH_ResultBudget (MCPA_Base + 123) /* bounded retained/accepted bytes, default 256 KiB */
#define MCPH_Enable 1
#define MCPH_Disable 2
#define MCPH_Refresh 3
#define MCPH_Remove 4

struct McpHubResult {
    ULONG operation, peer, generation, length;
    LONG outcome, effect, kind;
};

struct McpHubBuffer {
    char *data;
    ULONG capacity, length, generation;
};

struct McpHubInfo {
    mcp_hub_info peer;
    ULONG engine_bytes;             /* hub, directory and catalogs, excluding call blocks and OS */
    ULONG held_result_bytes, stack_bytes, workers;
#ifdef MCP_TEST_HUB_STACK
    ULONG sampled_worker, sampled_coordinator;
#endif
};

/* Create returns a starting handle; Info with peer 0 returns 0 starting,
 * 1 ready, -1 failed/closing. A successful Add and Submit return positive
 * IDs scoped to this handle. Peer controls return 1 on success. Take consumes
 * one result on 1, returns 0 when empty or -1 with required length when the
 * buffer is too small. No pointers into library storage are returned.
 * Close returns 0 until the worker pool has stopped and accepted results
 * have been taken, then 1 and consumes the handle. Only the owner uses these
 * vectors. Keep the library open and the wake bit registered until close. */
#ifdef MCP_VIA_LIB
#define McpHubCreate(t) \
    AROS_LC1(APTR, HubCreate, AROS_LCA(struct TagItem *, (t), A0), struct Library *, McpLibBase, 60, Mcp)
#define McpHubAdd(h, s, w) \
    AROS_LC3(LONG, HubAdd, AROS_LCA(APTR, (h), A0), AROS_LCA(const mcp_hub_server *, (s), A1), \
             AROS_LCA(const char **, (w), A2), struct Library *, McpLibBase, 61, Mcp)
#define McpHubPeer(h, p, a) \
    AROS_LC3(LONG, HubPeer, AROS_LCA(APTR, (h), A0), AROS_LCA(ULONG, (p), D0), AROS_LCA(ULONG, (a), D1), \
             struct Library *, McpLibBase, 62, Mcp)
#define McpHubInfo(h, p, o) \
    AROS_LC3(LONG, HubInfo, AROS_LCA(APTR, (h), A0), AROS_LCA(ULONG, (p), D0), AROS_LCA(struct McpHubInfo *, (o), A1), \
             struct Library *, McpLibBase, 63, Mcp)
#define McpHubCatalog(h, p, b) \
    AROS_LC3(LONG, HubCatalog, AROS_LCA(APTR, (h), A0), AROS_LCA(ULONG, (p), D0), AROS_LCA(struct McpHubBuffer *, (b), A1), \
             struct Library *, McpLibBase, 64, Mcp)
#define McpHubSubmit(h, p, t, a, w) \
    AROS_LC5(LONG, HubSubmit, AROS_LCA(APTR, (h), A0), AROS_LCA(ULONG, (p), D0), AROS_LCA(const char *, (t), A1), \
             AROS_LCA(const char *, (a), A2), AROS_LCA(LONG *, (w), A3), struct Library *, McpLibBase, 65, Mcp)
#define McpHubCancel(h, id) \
    AROS_LC2(LONG, HubCancel, AROS_LCA(APTR, (h), A0), AROS_LCA(ULONG, (id), D0), struct Library *, McpLibBase, 66, Mcp)
#define McpHubTake(h, o, b) \
    AROS_LC3(LONG, HubTake, AROS_LCA(APTR, (h), A0), AROS_LCA(struct McpHubResult *, (o), A1), \
             AROS_LCA(struct McpHubBuffer *, (b), A2), struct Library *, McpLibBase, 67, Mcp)
#define McpHubClose(h) \
    AROS_LC1(LONG, HubClose, AROS_LCA(APTR, (h), A0), struct Library *, McpLibBase, 68, Mcp)
#endif
#endif
