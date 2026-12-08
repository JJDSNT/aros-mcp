# Experimental managed HTTP client

Stage C embeds the existing hub state machine in `mcp.library 0.8`. The
stage B [experimental reference](experimental-async-client.md) and vectors 54–59
remain available for the pin reviewed by aros-agents. Vectors 60–68 are a
separate, private API for managed HTTP peers. Stage D remains gated on review.

Include `src/lib/mcplib_hub.h` with `MCP_VIA_LIB` and use the SDK's library
base convention. The creating task owns the handle, a registered signal bit
and the library open until successful close. A wake means state or results may
have changed. Read snapshots and drain results before waiting on the bit.

| Vector | Contract |
|---|---|
| 60 `McpHubCreate` | Create a starting group. Configure the wake bit, peer limit (1–8), worker count (2–4) and result-byte budget. A maximum of two groups per library base is enforced. |
| 61 `McpHubAdd` | Copy the existing hub server configuration and return a positive peer ID or −1 with a diagnostic. An added peer starts listing automatically. |
| 62 `McpHubPeer` | Enable, disable, refresh or remove a named peer. Disable/remove propagate cancellation. Removed IDs become invalid when the prior peer has returned every running operation. |
| 63 `McpHubInfo` | Query copied peer state, reason, counters and catalog generation. Peer zero queries group readiness and costs. A starting group returns 0. A failed or closing group returns −1. |
| 64 `McpHubCatalog` | Copy the current catalog and generation. Return 0 if unavailable, −1 with the required length for short storage, or 1 after copying. |
| 65 `McpHubSubmit` | Reserve bounded terminal storage and enqueue a tool invocation on a ready peer. Return a positive operation ID or −1 with a queue reason. |
| 66 `McpHubCancel` | Cancel the named operation. Stale and already delivered IDs cannot cancel a future operation. |
| 67 `McpHubTake` | Copy one terminal result to caller-owned storage. On result 1, return its credit. On −1, report the required size and retain the result. Zero means no terminal result. |
| 68 `McpHubClose` | Stop admission and let the coordinator cancel and join. Retry after wake and drain. Return 0 while execution or retained results pin the group, then 1 on destruction. |

Peer and operation identities are monotonic and scoped to one group. A peer's
catalog generation belongs to that identity. State changes are snapshots and
their wakes can coalesce. The catalog and result copy vectors return byte lengths
and leave text termination to the caller. Accepted operations retain one bounded terminal
result even if their peer disappears or the group starts closing. The hub
retains the previous valid catalog during refresh or failure, following its
existing behavior. Authority lives in the copied peer configuration. An explicit HTTP Host
over 79 bytes is refused to preserve the native HTTP origin boundary.

One coordinator owns clock, timer and group progress. It opens no socket
base. The worker pool shares workers across peer lanes and calls the same
deadline-aware HTTP operation path as stage B, including cancellation at the
first attempted requested write. The compatibility hub callers still use
their established blocking path. Admission rejects a peer configuration that
could occupy all of a group's workers. One stalled peer therefore leaves
room for another. Multiple stalled peers can fill the pool, while queued
operations remain budgeted and the coordinator can publish timeout results
without waiting for a worker. Existing backoff only relists. It does not
replay a tool invocation.

The default group reserves 24 KiB coordinator and two 64 KiB worker stacks.
Each configured peer allocates call buffers for one or two lanes, sized from
its answer profile. Result credits charge the peer's answer bound, up to the
group's explicit budget. The shared catalog parser allocates scratch on
first use and frees it after the last peer leaves. `engine_bytes` includes
hub/directory/catalog memory and excludes native call buffers and Exec/DOS
resources. Synchronous and stage B consumers keep their runtime allocation
profiles. Static library text increases for all opens in this build.

The group requires the same single-CPU AROS and task notification conditions
as stage B. Owner removal or the owner dropping its last library open withdraws
the wake destination and starts group shutdown.
Interrupted internal tasks can pin a bounded group under ADR 006. Native
async TLS, SMP, independent SDKs and worst-case whole-path stack still require
qualification. The legacy OpenCode bridge adapter remains available.
