# Architecture

The native mcp.library provides reusable client and server protocol infrastructure for AROS applications and OS services. The adopted initial direction is the stateless MCP 2026-07-28 revision over Streamable HTTP on bsdsocket.library. See decisions.md for authoritative scope and open choices.

| Layer | Scope |
|---|---|
| Core | Protocol, JSON/RPC/schema, transport abstraction, tool/resource registry, bounded request lifecycle |
| Complementary infrastructure | DNS-SD via dnssd.library/mdnsd; optional daemon, registry, activation and gateway |
| Project deliverables | Native library, application SDK, optional System MCP Server using public OS APIs |
| Validation/integration | Outside the library, in a form still open (ADR 010, proposed ADR 011): CAMD/MidiHub, ARexx, OpenPets |
| Future/outside core | VideoBridge, OpenAL, A2A, independent agent.library/agentd, inference and agent orchestration |

Applications own tool semantics; the library owns protocol mechanics. Compare direct library operation with optional daemon mediation; no mandatory daemon, kernel change or boot dependency. Exec ports, signals, DOS and timer.device are native mechanisms to evaluate. A local Exec IPC transport would be a nonstandard extension; stdio compatibility remains open. External TLS gateway is an option, not a security boundary for local tasks.

Local and remote models are equally valid; offline deployments must not require cloud services. External hosts can access MCP servers directly. A future native agent host can consume the client API without putting model inference into the library. See use-cases.md and system-mcp.md for domain details.
