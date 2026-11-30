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
