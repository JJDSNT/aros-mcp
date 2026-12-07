# client/: phase 2, AROS as an MCP client front end for the engine (O6 to O10)

Phase 2 is approved and runs in sequence. O6 and O7 are done, and nothing of them lives here:
- discovery is generic ([`src/core/mcp_disc`](../../../src/core/mcp_disc.h),
  [`src/app/mcp_watch`](../../../src/app/mcp_watch.h), `mcpdiscover WATCH`);
- the merged list is generic too ([`src/core/mcp_srvlist`](../../../src/core/mcp_srvlist.h));
- the app shows it through [patches/0002](../patches/0002-one-mcp-servers-list.patch);
- O8(a): the servers the app manages on the engine are kept by the generic
  [`src/core/mcp_srvcfg`](../../../src/core/mcp_srvcfg.h); the app adds, removes and re-applies them
  through [patches/0003](../patches/0003-manage-mcp-servers.patch). Issue and plan:
[ISSUE-0024](../../../AI_context/issues/ISSUE-0024.md), plan in
[opencode-interoperability.md](../../../docs/opencode-interoperability.md).

Scope, as recorded:

- **O6:** discover MCP servers announced by DNS-SD through `mcp.library` (`McpFind`). Nothing is
  contacted by being discovered.
- **O7:** one list in the app of the servers the engine knows (`GET /api/mcp`) and those AROS
  discovers, with their origins kept distinct. It extends the port's existing "MCP servers" list
  in its Status window rather than adding a second one. That list comes from the engine and has
  connect and disconnect already.
- **O8:** connect, disconnect and manage. Directly, through the engine's runtime routes (PUT,
  `connect`, `disconnect`, DELETE under `/api/experimental/mcp/{name}`, validated in O4), or
  bridged.
- **O9:** the engine using remote MCP servers through `mcp.library`: the phase 1 bridge
  generalized to N servers, the same layers (`oca_core`, `oca_bridge`, a caller, a link).
- **O10:** validation in both directions, with the guarantees of phase 1.

An observation from phase 1, settled in O7: client-MCP attachments (the bridge) do not appear in
the engine's `GET /api/mcp` list. Patch 0002 lists the app's own attachment from the bridge, as
Source Bridge. The engine gives no server URLs either, so engine rows never merge with discovered
ones ([O7 note](../../../AI_context/research/2026-12-07-opencode-o7.md)).
