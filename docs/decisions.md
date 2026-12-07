# Initial architecture decisions

These ADRs govern M0/M1, not a frozen ABI. Supersede them explicitly when experiments justify a change.

| ADR | Decision | Status / closure evidence |
|---|---|---|
| 001 | Target MCP 2026-07-28, stateless; no initialize or protocol sessions | Adopted target; pin normative spec and Inspector version, verify mandatory methods, metadata, headers and errors against reference fixtures |
| 002 | Native mcp.library supports client and server | Adopted; M1 server and M2 client demonstrate shared core |
| 003 | First transport Streamable HTTP over bsdsocket.library | Adopted direction; hosted interoperability and bounded parser tests |
| 004 | Start with application/json responses, no SSE | Adopted M1 scope, subject to normative transport requirements; streaming and legacy compatibility deferred |
| 005 | Explicit ownership and one local terminal outcome per accepted operation | Adopted invariant; race and allocation-failure tests before ABI |
| 006 | No guaranteed recovery of resources owned by an abnormally terminated local task | Adopted limitation; verify normal cleanup and document orphan cases; never reclaim live references speculatively |
| 007 | Inference and agent orchestration outside core | Adopted; no model or host dependency |
| 008 | Authorization is exposure policy, consent and audit, not memory isolation | Adopted; threat model and denial tests |
| 009 | Internal prototype before public ABI | Adopted; M0/M1 evidence and review before publishing vectors |
| 010 | mcp.library and MidiHub are mutually independent: neither builds, links, opens, ships or gates on the other | Adopted (maintainer, 2026-11-30); any integration is a separate optional adapter using only public interfaces of each side, owned by neither core; each must build, run and pass its tests with the other absent |
| 011 | Provider, endpoint and transport are separate; aggregation is not composition; asynchronous provider contract with sessions; no model chosen, no ABI | **Adopted** (maintainer, 2026-11-30): [adr-011.md](adr-011.md), from [provider-model.md](provider-model.md) and [provider-exercises.md](provider-exercises.md) (17 requirements) |
| 012 | TLS as an optional transport of the endpoint over a private mbedTLS (server handshake; per-instance arenas and mbedTLS's own mutexes, several TLS endpoints; in mcp.library through a CRT-free mcptls.library opened on demand); entropy or nothing; plaintext announced only with PLAIN | **Proposed** (2026-12-06): [adr-012.md](adr-012.md), from the [T1](../AI_context/research/2026-12-06-tls.md), [T2](../AI_context/research/2026-12-06-tls-t2.md) and [T3](../AI_context/research/2026-12-06-tls-t3.md) evidence |
| 013 | Dual-era MCP (2025-11-25 and 2026-07-28) through one shared core: the era per request in one dispatcher, a stateless legacy server served by default (switch `MCPA_Legacy`/`NOLEGACY`), modern answers byte-identical; one client run for the library and `mcpcall`, auto probing once with `server/discover`, never replaying what the caller asked for (`MCPR_STALE`); no cMCP source | **Proposed** (2026-12-06): [adr-013.md](adr-013.md), from the [D0](../AI_context/research/2026-12-06-dual-era-d0.md), [D2](../AI_context/research/2026-12-06-dual-era-d2.md) and [D3](../AI_context/research/2026-12-06-dual-era-d3.md) evidence |
| 014 | Era observability in the shared core and mcp.library: the server counts answered requests by era and version refusals in the loop (net task, nothing per client); the client keeps why its era was chosen, its fallbacks and resets with reasons; private, provisional queries; no allocation, lock or atomic added | **Proposed** (2026-12-06): [adr-014.md](adr-014.md), from the [evidence](../AI_context/research/2026-12-06-era-observability.md) (O4 used it) |
| 015 | Authentication of MCP clients on the AROS endpoint (direct mode): requirements (per request, before dispatch, no allocation, never logged, no credential over plaintext by default); options static bearer token, OAuth 2.1 resource server, mutual TLS, placement only; adopted: a bearer token, TLS-only by default, at one general check point; for the OpenCode bridge, pairing instead of the server password | **Accepted and implemented** (2026-12-06): [adr-015.md](adr-015.md). Endpoint token (`TOKENFILE`, `MCPA_AuthToken`), clients (`MCPC_AuthToken`), bridge pairing; host, engine and hosted AROS tests ([evidence](../AI_context/research/2026-12-06-opencode-auth.md)). Private ABI; no OAuth |

## Open decisions
- ADR 004 versus the specification: "All implementations MUST support ... the message patterns" includes subscribe and notify, which needs SSE over HTTP. Unresolved; see AI_context/issues/ISSUE-0005.md. No conformance claim until settled.
- Core reuse versus new code: compare pinned cMCP modern modules, license, dependencies, correctness and measured footprint.
- Concurrency and ownership mechanism: M0 state/ownership traces, cancellation races, worker shutdown and expunge experiments.
- Exec message ports: optional nonstandard local transport; assess framing, ownership and discovery after M1. stdio remains a compatibility investigation.
- TLS: compare native support and external gateway; gateway must not imply protected backend unless the backend channel is actually protected. M1 restricted test environment only.
- Regex: verify libc availability, JSON Schema regex semantics and m68k cost; never silently accept unsupported constraints. Determine required behavior from normative spec.
- DNS-SD draft and daemon/registry: M3 evidence; no mandatory daemon or boot dependency.
- NP_ExitCode: inspect native semantics for library-created processes; not a general crash recovery mechanism.

References: https://modelcontextprotocol.io/specification/2026-07-28/ ; https://github.com/modelcontextprotocol/inspector ; https://github.com/Simon-oid/cMCP .
