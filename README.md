# AROS MCP

Native Model Context Protocol infrastructure for AROS, enabling bidirectional interoperability between applications, system services and AI agents.

## Status
Incubation; prototypes of the server, client and DNS-SD discovery run on hosted AROS x86_64. No stable ABI, no TLS or authentication, no conformance claim. MIT license. Work is tracked in [AI_context](AI_context/current_state.md). The preferred direction is a native `mcp.library` supporting clients and servers, with an optional service daemon and independent domain adapters. MidiHub is a possible use case: neither project depends on the other.

## Discovery
Reuse AROS `dnssd.library` and `mdnsd` for network discovery. RFC 6762 and RFC 6763 define mDNS and DNS-SD. The IETF [Zero-Configuration Agent Discovery Internet-Draft](https://datatracker.ietf.org/doc/draft-jakab-dawn-agent-discovery-mdns/) proposes discovery of MCP and A2A services; it is not an approved RFC. Track its revisions and validate interoperability before freezing service identifiers. Discovery does not imply trust or authorization.

## Research documents
- [Architecture](docs/architecture.md)
- [ADR 011, provider, endpoint and transport](docs/adr-011.md), awaiting adoption
- [Native library](docs/mcp-library.md)
- [Research repertoire](docs/research.md)
- [Discovery](docs/discovery.md)
- [Security](docs/security.md)
- [Portability](docs/portability.md)
- [Validation](docs/validation.md)
- [Use cases](docs/use-cases.md)
- [Roadmap](docs/roadmap.md)

Target m68k, ARM, x86 and x86-64. Select implementation and dependencies through measured experiments, not premature commitments.

## Model independence
Support local and remote LLM hosts without requiring cloud access. Fully offline operation (on-device or isolated LAN) is a validation goal. OpenPets is a candidate desktop integration; see [use cases](docs/use-cases.md). Inference and agent orchestration remain outside the MCP core.

## System and application interoperability
The native MCP infrastructure is intended for both operating-system services and applications. A candidate explicit deliverable is an optional System MCP Server exposing authorized OS capabilities through public AROS APIs. The application SDK supports both providers and consumers. Neither kernel modifications nor MCP at boot are prerequisites. See [system integration](docs/system-mcp.md). Future agent orchestration remains independent of the MCP core.

## Implementation starting point
See [initial ADRs](docs/decisions.md) and [M0–M5 gates](docs/roadmap.md). The initial target is stateless MCP 2026-07-28, native Streamable HTTP with JSON responses, and an internal prototype before public ABI stabilization.
