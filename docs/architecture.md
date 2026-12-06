# Architecture

The native mcp.library provides reusable client and server protocol infrastructure for AROS applications and OS services. The adopted initial direction is the stateless MCP 2026-07-28 revision over Streamable HTTP on bsdsocket.library. See decisions.md for authoritative scope and open choices.

| Layer | Scope |
|---|---|
| Core | Protocol, JSON/RPC/schema, transport abstraction, tool/resource registry, bounded request lifecycle |
| Complementary infrastructure | DNS-SD via dnssd.library/mdnsd; optional daemon, registry, activation and gateway |
| Project deliverables | Native library, application SDK, optional System MCP Server using public OS APIs |
| Validation/integration | Outside the library, in a form still open (ADR 010, ADR 011): CAMD/MidiHub, ARexx, OpenPets |
| Future/outside core | VideoBridge, OpenAL, A2A, independent agents.library/agentsd, inference and agent orchestration |

Applications own tool semantics; the library owns protocol mechanics. Compare direct library operation with optional daemon mediation; no mandatory daemon, kernel change or boot dependency. Exec ports, signals, DOS and timer.device are native mechanisms to evaluate. A local Exec IPC transport would be a nonstandard extension; stdio compatibility remains open. External TLS gateway is an option, not a security boundary for local tasks.

Local and remote models are equally valid; offline deployments must not require cloud services. External hosts can access MCP servers directly. A future native agent host can consume the client API without putting model inference into the library. See use-cases.md and system-mcp.md for domain details.

## Optional bidirectional integration with AROS Agents

Architectural principle (2026-12-05): `mcp.library` and the proposed [`agents.library`](https://github.com/JJDSNT/aros-agents/blob/main/docs/providers.md) remain independently usable, with no mandatory or circular dependencies.

An optional external adapter may use both libraries to let native agents consume MCP capabilities through the client API and selectively expose their own capabilities through endpoint/provider interfaces. Both roles may coexist in the same agent. Existing endpoint policies, authorization, bounded request lifecycles and cancellation contracts must be preserved; discovery does not confer trust.

MCP remains protocol infrastructure, not an agent runtime or a replacement for native agent IPC. Conventional MCP applications must work without agents.library, and native agents must work without mcp.library.

This is a future interoperability direction, not a new implementation milestone or public ABI commitment. Adapter design belongs to the aros-agents phase and does not change the current MCP roadmap.

### Adapter ownership

The optional bidirectional adapter will initially be developed in the [aros-agents repository](https://github.com/JJDSNT/aros-agents/blob/main/docs/providers.md), as a separate component outside the agents.library core. Its implementation is not a responsibility of mcp.library or a deliverable of the current MCP roadmap. Neither library acquires a mandatory build-time or runtime dependency on the other.

The adapter's packaging remains open. No third repository is planned. Any future consolidation of the two existing repositories would be an organizational decision and must preserve library independence.

## OpenCode-first multitransport direction

See [OpenCode interoperability and transport research](opencode-interoperability.md). Prioritize a minimal client-MCP responder using the port's existing WebSocket transport, then demonstrate a native MCP tool via loopback. Continue dual-era validation independently; direct HTTP is a parallel control, not a pilot gate. Keep application-specific adapters outside the core. Full optional WS/WSS client/server, stdio, Exec IPC and external message transports are complementary goals, not prerequisites for the first OpenCode delivery. Preserve bounded lifecycle, independent builds and optional transport costs.
