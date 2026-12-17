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

Status (2026-12-07): the gates' internal work is closed in ISSUE-0001 (core), 0002 (ownership),
0003 (hosted server) and 0012 (the internal mcp.library, L1 to L6). M3's DNS-SD is in ISSUE-0014, done. ISSUE-0004 ran the official conformance
tool for both revisions and the Inspector (done 2026-12-07); no full conformance is claimed. OAuth is
an evaluation in the backlog ([ISSUE-0031](../AI_context/issues/ISSUE-0031.md)). The public ABI is not stable ([ISSUE-0030](../AI_context/issues/ISSUE-0030.md),
stages A–C accepted, D in progress). Plaintext off loopback needs TLS or the lab's `LABPLAIN`
([ISSUE-0010](../AI_context/issues/ISSUE-0010.md), done 2026-12-07). `ardamcp` has TLS, Bearer and
https publication ([ISSUE-0027](../AI_context/issues/ISSUE-0027.md), done).

Each gate records reproducible commands, versions, outcomes and known limitations. Test lifecycle properties as soon as the relevant mechanism exists; do not defer them to M4. Abnormal local task death is not a leak-free acceptance promise. Review public ABI only after prototype evidence. Prototypes exist for M0 to M3; no gate is closed and no conformance is claimed. State and evidence: AI_context/current_state.md.

## OpenCode interoperability (a parallel workstream)

This workstream is not a gate in the table above and does not change it. Plan and contracts are in
[opencode-interoperability.md](opencode-interoperability.md).

| Phase | Steps | Status |
|---|---|---|
| 1. AROS as an MCP server for the engine | O1 contract, O2 isolated attachment, O3 a native tool through mcp.library with Zune, O4 direct HTTP control, O5 reproducible example | Done on hosted AROS ([ISSUE-0023](../AI_context/issues/ISSUE-0023.md)); reference implementation in [examples/opencode4aros](../examples/opencode4aros/README.md). O5.1 follow-up ([ISSUE-0025](../AI_context/issues/ISSUE-0025.md)), **closed 2026-12-06** with the maintainer's approval: headless app, eras, deterministic cancel, several clients, WSS and native TLS on host and hosted AROS, authentication ([ADR 015](adr-015.md), implemented: Bearer over TLS on endpoints, pairing on the bridge). Remaining limitations, kept open: m68k builds but refuses for want of entropy (no bridge there); the engine's routes are experimental and pinned to v2.4.5; one static token per endpoint, no OAuth; two TLS stacks in the bridge; legacy cancel not acted on (ISSUE-0022); the app builds for x86_64 only. |
| 2. AROS as an MCP client front end for the engine | O6 discovery through `McpFind`, O7 one list of engine-known and discovered servers, O8 connect and manage, O9 the engine using remote tools through mcp.library, O10 validation in both directions | Approved 2026-12-06, steps in sequence ([ISSUE-0024](../AI_context/issues/ISSUE-0024.md)). O6 (discovery followed over time, generic `mcp_disc`/`mcp_watch`) closed 2026-12-07; O7 (one "MCP servers" list: Source, State and Access apart; generic `mcp_srvlist`) approved 2026-12-07; O8(a) (servers managed on the engine, direct path; generic `mcp_srvcfg`) approved 2026-12-07; O8(b) with O9 (bridged servers, several at once; generic `mcp_hub`) done 2026-12-07 after the corrective step on Ash's independent validation ([ISSUE-0029](../AI_context/issues/ISSUE-0029.md)), on OpenCode4Aros 1.0.0; O10 (validation in both directions) closed 2026-12-07 ([results](../AI_context/research/2026-12-07-o10-results.md)). **Phase 2 done 2026-12-07**; its limits are in ISSUE-0024 |

Neither phase waits for aros-websockets, the TLS consolidation or the m68k entropy work: those stay
independent fronts. The example is not part of
mcp.library's ABI.

## Native client and transports (approved sequence)

The [joint investigation](client-execution-and-transports.md) proposes bounded native
outbound execution and staged integration of the hub under ISSUE-0030. ISSUE-0019
supplies stdio and Exec requirements before ABI stabilization. D4 can resume on the
verified experimental HTTP client and deferred-provider composition gate. The local
bindings and public SDK review follow their own acceptance gates.

The stage B review also records the independent ISSUE-0032 and ISSUE-0033 results and any outstanding validation.

The [A/B evidence](../AI_context/research/2026-12-08-http-async-a-b.md) records
the native composition runs and experimental artifacts. The maintainer accepted A and B at `108b600` within the demonstrated scope and authorized C. The maintainer accepted C at `931204e` within its demonstrated scope and authorized D.
The maintainer accepted aros-agents D4 at `4e9bdb9` on the unchanged
MCP checkpoint `b8e30b7`. The priority is now aros-inference E5.
Transport expansion, OpenCode follow-up and public ABI stabilization remain
suspended. Preserve the full Stage D plan and qualification ledger.
ISSUE-0016 remains tracked for potential public contract implications.
[Consumer integration and D4 acceptance](consumer-integration-review.md)

The [stage C evidence](../AI_context/research/2026-12-08-managed-client-c.md)
adds optional managed HTTP peers and a shared worker pool. Its scope and
resource measurements remain the baseline for D.

## Optional Skills distribution and Code Mode (research backlog)

Recorded 2026-12-17. These are independent evaluations, not new M0–M5 gates
or additions to Express. Resume only with explicit prioritization; existing
transport and ABI plans remain unchanged (ADR 007, 008, 011).

| Topic | Boundary and references | Tracking |
|---|---|---|
| MCP Skills Extension | Optional client/server protocol binding for Agent Skills, SEP-2640 (Beta specification); activation and execution remain with the agent host | [ISSUE-0034](../AI_context/issues/ISSUE-0034.md) |
| Code Mode | Optional tool discovery/composition pattern; OpenCode already demonstrates client-side interoperability. Evaluate host-side and gateway patterns, isolation and measured cost before selecting a runtime | [ISSUE-0035](../AI_context/issues/ISSUE-0035.md) |

Keep mcp.library independently usable without agents.library or a code
runtime. Any aros-agents integration must remain optional and coordinated.
