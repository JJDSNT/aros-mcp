# AROS MCP

**Native infrastructure for agentic computing on AROS.**

AROS MCP brings the [Model Context Protocol](https://modelcontextprotocol.io/) to AROS as
part of the system rather than as a bridge running elsewhere. Applications, system
services, scripts and AI agents meet through one shared mechanism, in both directions:
AROS **provides** capabilities to agents, AROS **consumes** capabilities of other systems,
and the two **discover** each other on the network.

An application should not need its own MCP stack to take part. It describes what it can
do; the protocol, the limits, the network and the life of each request are the
infrastructure's business.

> Experimental. There is working code, and no stable API or ABI. Connections are plain
> HTTP without authentication: use it on a trusted test bench only. No claim of protocol
> conformance is made.

## What it is for

- **System administration.** Ask for the volumes of a machine, inspect services, carry
  out maintenance with the consent each step deserves.
- **MIDI and music.** An agent composes and arranges for the instruments that are really
  there, while the sequencer keeps the time. No note travels through MCP.
- **Audiovisual production.** Prepare, assemble and supervise work; media itself moves on
  its own paths.
- **Blender and other creative tools.** AROS applications call tools offered by programs
  on other systems, and offer their own.
- **ARexx.** Existing ports become capabilities through explicit descriptions, and scripts
  gain access to tools anywhere.
- **Desktop assistants.** A companion on the Workbench, or an agent across the room, using
  the same capabilities, whatever model is behind it.

These are directions, not a list of finished integrations. See
[use cases](docs/use-cases.md).

## How it fits together

```mermaid
flowchart LR
    subgraph outside [Other systems]
        agent["AI agent or host"]
        remote["MCP servers<br/>e.g. Blender"]
    end
    subgraph aros [AROS]
        subgraph endpoint [Endpoint]
            policy["identity, exposure,<br/>limits, publication"]
        end
        subgraph providers [Providers]
            plain["plain callback"]
            task["another task"]
            module["loaded module"]
        end
        client["Native client"]
        app["Applications, scripts,<br/>services"]
        native["CAMD, DOS, ARexx<br/>and other native APIs"]
        dnssd["dnssd.library"]
    end
    agent -- "transport" --> policy
    policy --> plain & task & module
    plain & task & module --> native
    app --> client -- "transport" --> remote
    policy -. "announce" .-> dnssd
    dnssd -. "discover" .- agent
```

Three things are kept apart ([ADR 011](docs/adr-011.md)):

- A **provider** owns capabilities and the code that answers for them.
- An **endpoint** is where MCP is spoken: identity, policy, limits, publication.
- A **transport** carries bytes.

Providers of different kinds live side by side. A small program registers a function and
is done; it does not link what it does not use. A service may answer later from its own
task, come and go, or be loaded and unloaded. Faulty ones are bounded in what they consume
through the contract; that is accounting, not memory protection. Which model suits which
component is deliberately left open.

Subsystems keep their own APIs and go on cooperating through them. Joining capabilities
into something meaningful is the agent's work, not the infrastructure's.

AROS MCP is **independent of AI**: no model, inference engine or agent host is included or
assumed, local or remote. Discovery uses the system's own DNS-SD, and finding a service is
never a reason to trust it.

## Where it stands

| | Demonstrated on AROS | Planned or open |
|---|---|---|
| Provide | server over Streamable HTTP, several endpoints in one program, tools | resources, prompts, change notifications |
| Consume | native client, checked against an official test tool | multi round-trip requests, TLS |
| Discover | publish, browse and follow changes over DNS-SD | secure endpoints, several interfaces |
| Providers | plain callbacks, another task, loaded module with deferred answers; small CAMD and ARexx providers, the same source as task, module and server of its own | registration and activation, providers with resources and bulk data |
| Trust | per-tool exposure, bounded resources, strict input checking | TLS, authentication, policy by declared effects |
| Form | programs and internal code | shared `mcp.library`, application SDK, system provider |

Evidence, limits and open work are in [AI_context](AI_context/current_state.md).

## Documentation

- [Decisions](docs/decisions.md) and [ADR 011](docs/adr-011.md): provider, endpoint, transport
- [Provider model](docs/provider-model.md), [exercises](docs/provider-exercises.md), [lifecycle principles](docs/operation-lifecycle.md)
- [Architecture](docs/architecture.md), [native library](docs/mcp-library.md), [system integration](docs/system-mcp.md)
- [Discovery](docs/discovery.md), [security](docs/security.md), [portability](docs/portability.md)
- [Use cases](docs/use-cases.md), [validation](docs/validation.md), [research](docs/research.md), [roadmap](docs/roadmap.md)

`make test` builds and runs the host tests. `tools/build-aros.sh` cross-builds the programs.

[MIT license](LICENSE).
