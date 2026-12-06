# Implementation gates

The first goal is a small native, testable protocol implementation, not a complete agent platform. See decisions.md for adopted constraints.

| Gate | Deliverable | Acceptance evidence |
|---|---|---|
| M0 | Internal protocol and ownership prototype; compare cMCP modules | Pin sources/licenses/spec; trace request ownership and terminal transitions; race cancel/complete, allocation failure, normal owner shutdown, worker exit and attempted expunge with active references where applicable; record limitations for abnormal task death |
| M1 | AROS hosted read-only server, Streamable HTTP JSON, server/discover, tools/list, tools/call, list_volumes | Pinned modern Inspector/reference client; mandatory wire behavior, malformed and oversized input, disconnect, timeout, cancel of an in-flight test operation, bounded resources and repeated teardown; no public ABI required |
| M2 | Native client using shared core against reference server | Discovery and calls, remote failures, timeout/cancel races, normal task shutdown and expunge safety |
| M3 | DNS-SD publication and browsing using dnssd.library | Draft compatibility, add/remove/change, reconfiguration, cancellation and teardown |
| M4 | m68k validation plus modern architectures | Early footprint sampling in M0/M1; full stack/heap/binary/latency measurements, endian/alignment and low-memory tests, repeated lifecycle tests |
| M5 | System MCP and application SDK; capability providers outside the library, in the form ADR 011 settles; see ADR 010 | Scoped OS tools, authorization; for providers, native CAMD ownership, real-time separation and tests with each side absent |

Each gate records reproducible commands, versions, outcomes and known limitations. Test lifecycle properties as soon as the relevant mechanism exists; do not defer them to M4. Abnormal local task death is not a leak-free acceptance promise. Review public ABI only after prototype evidence. Prototypes exist for M0 to M3; no gate is closed and no conformance is claimed. State and evidence: AI_context/current_state.md.

## OpenCode interoperability (a parallel workstream)

This workstream is not a gate in the table above and does not change it. Plan and contracts are in
[opencode-interoperability.md](opencode-interoperability.md).

| Phase | Steps | Status |
|---|---|---|
| 1. AROS as an MCP server for the engine | O1 contract, O2 isolated attachment, O3 a native tool through mcp.library with Zune, O4 direct HTTP control, O5 reproducible example | Done on hosted AROS ([ISSUE-0023](../AI_context/issues/ISSUE-0023.md)); reference implementation in [examples/opencode4aros](../examples/opencode4aros/README.md). O5.1 follow-up ([ISSUE-0025](../AI_context/issues/ISSUE-0025.md)): headless app, eras, deterministic cancel, several clients, WSS and native TLS on host and hosted AROS; m68k builds and refuses for want of entropy. Closure awaits the maintainer; direct-mode authentication is [ADR 015](adr-015.md), proposed. |
| 2. AROS as an MCP client front end for the engine | O6 discovery through `McpFind`, O7 one list of engine-known and discovered servers, O8 connect and manage, O9 the engine using remote tools through mcp.library, O10 validation in both directions | Assessed, not started; waits for the approval of the O5.1 closure ([ISSUE-0024](../AI_context/issues/ISSUE-0024.md)) |

Neither phase waits for aros-websockets or for the TLS consolidation. The example is not part of
mcp.library's ABI.
