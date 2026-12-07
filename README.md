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

> Experimental. There is working code, and no stable API or ABI. An endpoint can require a Bearer
> token over TLS ([ADR 015](docs/adr-015.md)); without one it is protected only by where it
> listens. TLS needs an entropy source (not on m68k today). Use it on a trusted test bench only.
> No claim of protocol conformance is made.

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
| Trust | per-tool exposure, test tools only with `TEST`, bounded resources, strict input checking, optional TLS (server and verified client, hosted AROS), Bearer token over TLS on endpoints ([ADR 015](docs/adr-015.md)), the OpenCode bridge paired with the engine instead of holding its password | OAuth, several tokens per endpoint, TLS on m68k, policy by declared effects |
| Form | `mcp.library` (internal, provisional), `mcptls.library`, programs | public SDK and ABI, system provider |
| Applications | [OpenCode4Aros](examples/opencode4aros/README.md), phase 1 closed (2026-12-06): AROS tools for the OpenCode engine through a bridge (the port's own WebSocket), in the port's Zune app, headless or windowed, paired with the engine; and the engine dialling AROS directly with a Bearer token | phase 2 (O6 to O10) **done 2026-12-07**: discovery followed over time, one "MCP servers" list, servers managed on the engine or bridged by the app (several at once, generic `mcp_hub`), on OpenCode4Aros 1.0.0, validated in both directions (O10); limits in [ISSUE-0024](AI_context/issues/ISSUE-0024.md) |

Evidence, limits and open work are in [AI_context](AI_context/current_state.md).

## Authentication

An endpoint can require a static Bearer token, over TLS ([ADR 015](docs/adr-015.md)):

```
mcpserver EXPOSE list_volumes LISTEN 0.0.0.0 HOST 192.168.1.20 TLSCERT ec.crt TLSKEY ec.key TOKENFILE ENVARC:mcp.token
```

- The token is the first line of `TOKENFILE` (16 to 256 characters of `A-Za-z0-9-._~+/`, `=` at
  the end). It is never given on the command line, where `Status` would show it, and never printed.
- A request without it gets `401` with `WWW-Authenticate: Bearer` before any tool, route or method
  is considered.
- A token over plaintext is refused at start; `PLAINAUTH` allows it for a lab.
- **Plaintext HTTP stays on loopback.** Off loopback a server needs TLS, or `LABPLAIN`, an
  explicit lab option distinct from `LISTEN`; without either it does not start (ISSUE-0010).
- `ardamcp` (ARDA's diagnostics) takes the same options from the same module (`src/app/mcp_secopt`):
  with TLS, a token and `PUBLISH`, it is discovered as https and can be added from the app's
  discovery with its token file (ISSUE-0027).
- Clients:
  - the OpenCode engine: `"headers": {"Authorization": "Bearer ..."}, "oauth": false`, verified
    in all three protocol settings;
  - `mcpcall`: `MCP_TOKENFILE`;
  - programs: `MCPC_AuthToken` on `mcp.library` (private).

The OpenCode bridge does not need the engine's server password. Make a pairing code on the engine
side (`opencode pair`) and run `mcpattach ... PAIR code TOKENFILE file`. The code is redeemed once
for the engine's session token, stored with owner-only protection and used from then on.

- The token lasts 30 days, survives engine restarts with the same password, and is revoked by
  changing the password.
- When the engine refuses it, the bridge stops and says to pair again. It does not retry.
- `NATIVETOKEN file` gives the bridge the native endpoint's token.

Full OAuth is not implemented.

## Known limitations

- **Authentication is one static token per endpoint,** rotated by hand (restart with a new file);
  no OAuth, no client certificates. Without `TOKENFILE`, protection is placement (loopback, or off
  it only with TLS or the lab's `LABPLAIN`), the `Host` allowlist and exposure by name. Claude Code and the SDKs were not yet run
  against a protected endpoint.
- **m68k has no entropy source** on the tested image: TLS refuses there, and so does the OpenCode
  bridge (libcurl's init never returns without one; the bridge checks first and says so). The m68k
  entropy, the shared TLS and the WebSocket service are independent fronts.
- **One plain tool at a time** per `mcp.library` endpoint by default (`max_sync = workers - 1`).
- **Legacy-era cancellation** (`notifications/cancelled`) is not acted on (ISSUE-0022).
- **Native SMP** and an SDK with `tc_SpinLock` are not tested. Binaries are built per SDK and
  stamped; one built for another SDK is not expected to run.
- **The OpenCode example** (phase 1 closed, these limitations kept, see
  [ISSUE-0025](AI_context/issues/ISSUE-0025.md)) pins engine v2.4.5 and uses its experimental
  routes:
  - its bridge carries two TLS stacks, curl/OpenSSL for the engine and `mcptls.library` for the
    native side ([evaluation](AI_context/research/2026-12-06-bridge-crypto-duplication.md));
  - it authenticates to the engine with Basic: either the server password, or, with `PAIR`,
    the engine's session token. The engine's pairing route takes the code in the URL path; the
    engine logs a refused code (used or wrong) at info level;
  - the engine serves plain HTTP: WSS needs a TLS front, and over `http://` the Basic credential
    travels in clear;
  - the patched app builds for x86_64 only;
  - hosted benches backdate certificates (hosted AROS keeps local time).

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
