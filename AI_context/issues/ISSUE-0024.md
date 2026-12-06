---
id: ISSUE-0024
title: "OpenCode pilot phase 2: AROS as an MCP client front end for the engine (O6 to O10)"
status: backlog
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0023, ISSUE-0014]
---

# Why

Phase 2 explores mcp.library's client role for the engine, alongside the server role of phase 1.
It does not replace the engine's own remote MCP client, OAuth or configuration.

# What

- **O6:** discovery of MCP servers by DNS-SD through mcp.library (`McpFind`).
- **O7:** one list in Zune of the servers the engine knows (`GET /api/mcp`) and those AROS
  discovers, with their origins kept distinct.
- **O8:** connecting, disconnecting and managing native servers. Two ways:
  - directly, through the engine's runtime routes (`PUT`, `connect`, `disconnect` and `DELETE`
    under `/api/experimental/mcp/{name}`);
  - bridged.
- **O9:** the engine using tools of remote MCP servers through mcp.library. The bridge, built in
  phase 1, is generalized to N servers.
- **O10:** validation of both directions: TLS, dual-era, discovery, cancellation, connection
  recovery.

# Contracts and assessment

See the [O3 to O5 note, phase 2](../research/2026-12-06-opencode-o3-o5.md#phase-2-o6-to-o10-feasibility-and-contracts).
In short:

- **Two paths, chosen by reachability, never both for one server by default.** In the direct path
  the engine dials the server. In the bridged path only AROS reaches it, or TLS is verified with
  AROS's trust store.
- **Ownership.** DNS-SD, TCP/IP and TLS keep their native owners. WebSocket belongs to
  aros-websockets once it exists. mcp.library learns nothing of OpenCode.
- **Runtime additions are re-applied by the front end.** The engine keeps them only until it
  restarts.
- **The O3 call semantics hold** for every bridged server.
- **Only tools are proxied.**

# Risks and open questions

- **Upstream routes.** The engine's routes are experimental; the work is pinned to v2.4.5.
- **Memory.** About 1.2 MB per bridge as built, too much for several attachments on m68k.
  Attachments should share workers.
- **Identity across sources.** The proposal is a normalized URL, with names that may collide.
- **Discovery changes.** Polling at first; whether `McpFind` needs a change-notification form is
  an ABI question.
- **Reachability.** mDNS names resolved by AROS may not resolve on the engine's host.
- **Authentication.** Tickets instead of Basic.
- **Upstream legacy servers.** Their cancellation semantics vary, and the effect is reported as
  unknown.

# Order

1. O6 and O7 first: read-only.
2. O8(a), mostly proven by O4.
3. O8(b) and O9 as one piece of work.
4. O10 last, with benches growing at each step.

Nothing here waits for aros-websockets or for the TLS consolidation.

# Notes from phase 1 (2026-12-06)

- `examples/opencode4aros/client/` holds the scope; nothing is built.
- Client-MCP attachments do not appear in the engine's `GET /api/mcp`, so not in the app's "MCP
  servers" list (O7 must show them from the bridge).
- The bridge's layers (`oca_core`, `oca_bridge`, a caller, `oca_link`, `oca_front`) are the base
  for O9.
- 2026-12-06: not started. Phase 2 waits for the maintainer's approval of the O5.1 closure
  (ISSUE-0025).

