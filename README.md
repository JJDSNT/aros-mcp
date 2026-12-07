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

> Experimental. There is working code, and no stable API or ABI. Endpoints do not authenticate
> clients yet: a static Bearer token, which the OpenCode engine was verified to send, is proposed in
> [ADR 015](docs/adr-015.md). TLS is optional and needs an entropy source (not on m68k today). Use
> it on a trusted test bench only. No claim of protocol conformance is made.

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
| Provide | server over Streamable HTTP in both MCP eras (2025-11-25 and 2026-07-28), several endpoints in one program, tools, era counters | resources, prompts, change notifications |
| Consume | native client in both eras (auto, modern, legacy), with why an era was chosen; Claude Code, the Python and TypeScript SDKs and the OpenCode engine as clients of AROS | multi round-trip requests |
| Discover | publish, browse and follow changes over DNS-SD; builds without DNS-SD for SDKs that lack it | several interfaces |
| Providers | plain callbacks, another task, loaded module with deferred answers; small CAMD and ARexx providers | registration and activation, providers with resources and bulk data |
| Trust | per-tool exposure, test tools only with `TEST`, bounded resources, strict input checking, optional TLS (server and verified client, hosted AROS) | client authentication ([ADR 015](docs/adr-015.md)), TLS on m68k, policy by declared effects |
| Form | `mcp.library` (internal, provisional), `mcptls.library`, programs | public SDK and ABI, system provider |
| Applications | [OpenCode4Aros](examples/opencode4aros/README.md): AROS tools for the OpenCode engine through a bridge (the port's own WebSocket), in the port's Zune app; and the engine dialling AROS directly | phase 2: discovery and remote tools from the app |

Evidence, limits and open work are in [AI_context](AI_context/current_state.md).

## Known limitations

- **No client authentication on endpoints.** Protection is placement (loopback unless `LISTEN`),
  the `Host` allowlist and exposure by name. Bearer over `mcptls.library` is proposed
  ([ADR 015](docs/adr-015.md)), not implemented.
- **m68k has no entropy source** on the tested image: TLS refuses there, and so does the OpenCode
  bridge (libcurl's init never returns without one; the bridge checks first and says so).
- **One plain tool at a time** per `mcp.library` endpoint by default (`max_sync = workers - 1`).
- **Legacy-era cancellation** (`notifications/cancelled`) is not acted on (ISSUE-0022).
- **Native SMP** and an SDK with `tc_SpinLock` are not tested. Binaries are built per SDK and
  stamped; one built for another SDK is not expected to run.
- **The OpenCode example** pins engine v2.4.5 and uses its experimental routes:
  - its bridge carries two TLS stacks, curl/OpenSSL for the engine and `mcptls.library` for the
    native side ([evaluation](AI_context/research/2026-12-06-bridge-crypto-duplication.md));
  - it authenticates to the engine with Basic and the server password; pairing tokens are the
    verified alternative, not yet used.

## Documentation

- [Decisions](docs/decisions.md) and [ADR 011](docs/adr-011.md): provider, endpoint, transport
- [OpenCode interoperability](docs/opencode-interoperability.md) and its [reference implementation](examples/opencode4aros/README.md)
- [Provider model](docs/provider-model.md), [exercises](docs/provider-exercises.md), [lifecycle principles](docs/operation-lifecycle.md)
- [Architecture](docs/architecture.md), [native library](docs/mcp-library.md), [system integration](docs/system-mcp.md)
- [Discovery](docs/discovery.md), [security](docs/security.md), [portability](docs/portability.md)
- [Use cases](docs/use-cases.md), [validation](docs/validation.md), [research](docs/research.md), [roadmap](docs/roadmap.md)

`make test` builds and runs the host tests; [test benches](docs/test-benches.md) lists the others
(hosted AROS and emulated m68k). `tools/build-aros.sh OUT` cross-builds the programs, once per SDK:
an AROS binary runs only on a system built from a matching SDK, and each `$VER` is stamped with
the target, task layout and library-base convention it was built for. Options: `AROS_RTLIB`
(instead of `-lgcc`), `AROS_NODNSSD=1` (no DNS-SD headers), `AROS_CFLAGS`, `AROS_BUILD_ID`.

[MIT license](LICENSE).
