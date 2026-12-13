# AROS MCP

**Native infrastructure for agentic computing on AROS.**

AROS MCP brings the [Model Context Protocol](https://modelcontextprotocol.io/) to AROS as reusable native system infrastructure. Applications, services and scripts can expose their capabilities to MCP clients and consume capabilities offered by other systems without implementing their own protocol stack.

Built around `mcp.library`, the project addresses bidirectional interoperability, operation and component lifecycles, bounded execution, discovery, security and protocol evolution. Native subsystems retain ownership of their APIs and operations.

> **Status:** Experimental, with working native components and demonstrated interoperability. The API and ABI are provisional. Full protocol conformance and production readiness are not claimed. Use only in trusted test environments.

## Architectural principles

- **Bidirectional interoperability.** Native client and server roles share protocol infrastructure. AROS can provide capabilities to external hosts and consume remote tools independently of any particular model or agent runtime.
- **Explicit lifecycle management.** Accepted operations have one local terminal outcome. Cancellation, completion and quiescence are distinct; cancellation does not undo effects, and an interrupted remote operation may have an unknown effect. Borrowed storage remains accounted for until returned or proven safe to reclaim. Library expunge is deferred while outstanding ownership prevents safe unloading.
- **Modular provider architecture.** Providers, endpoints and transports have separate responsibilities. Direct callbacks, independent tasks and loaded modules can coexist, including deferred answers through provider sessions.
- **Bounded execution.** Admission, queues, worker counts, deadlines, result storage and provider budgets are explicit. Session generations and request serials distinguish stale responses. Quarantine retains accounting for outstanding loans rather than reclaiming potentially live storage.
- **Native asynchronous execution.** Sequential clients retain a direct blocking path; optional library-owned processes support asynchronous HTTP calls and managed groups of peers. Consumers receive completion notifications without having to drive network progress themselves.
- **Dynamic discovery.** Native DNS-SD publication, browsing and change monitoring complement MCP capability discovery. Discovery is neither authentication nor authorization.
- **Security and trust.** Explicit exposure, input validation, bounded resources, optional verified TLS and endpoint authentication establish protocol-level boundaries. These do not constitute native memory isolation.
- **Proportional resource use.** Optional facilities are used only where needed. Smaller resource profiles should refuse work sooner rather than silently weaken the contract.
- **Protocol evolution.** A shared core handles the demonstrated 2025-11-25 and 2026-07-28 protocol revisions, with observable version selection and no automatic replay of an uncertain requested operation.

See [architectural decisions](docs/decisions.md), [ADR 011](docs/adr-011.md) and [operation lifecycle](docs/operation-lifecycle.md).

## Architecture

```mermaid
flowchart LR
    subgraph external [External environments]
        host["MCP clients and agent hosts"]
        remote["MCP servers"]
    end
    subgraph aros [AROS]
        app["Applications, services and scripts"]
        subgraph lib ["mcp.library"]
            endpoint["Endpoints: exposure, policy, limits"]
            provider["Provider sessions and dispatch"]
            client["Native client"]
            async["Optional async and managed clients"]
        end
        native["Native providers and system APIs"]
        dns["dnssd.library"]
        tls["mcptls.library"]
    end
    host <-->|Streamable HTTP| endpoint
    endpoint <--> provider
    provider <--> native
    app --> client
    app --> async
    async --> client
    client <-->|Streamable HTTP| remote
    endpoint -. publication .-> dns
    app -. discovery .-> dns
    endpoint -. optional TLS .-> tls
    client -. optional TLS .-> tls
```

The diagram shows logical responsibilities, not a frozen ABI or a complete transport matrix.

A **provider** owns capabilities and their implementation. An **endpoint** aggregates and exposes capabilities under its identity, policy and limits. A **transport** carries messages. Aggregation is not workflow composition: joining capabilities into application behavior remains the responsibility of the application or agent runtime.

The library uses native AROS mechanisms for tasks, signals, synchronization and lifecycle tracking. Optional TLS is provided by `mcptls.library`; discovery uses `dnssd.library`. Domain-specific providers remain outside the generic infrastructure.

## Implementation status

| Area | Demonstrated or implemented within qualified scope | Open or planned |
|---|---|---|
| Server | Streamable HTTP, multiple endpoints, tools, protocol revision counters | Resources, prompts, change notifications |
| Client | Native sequential calls, automatic and explicit revision selection, observable outcomes | Multi-round-trip requests |
| Execution | Bounded asynchronous HTTP client and optional managed multi-peer client (stages A–C accepted) | Async TLS and wider native qualification |
| Providers | Callbacks, independent tasks, loaded modules, deferred answers | Extended registration and activation, resources and bulk references |
| Lifecycle | Provider sessions, loan accounting, quarantine, task-exit tracking and expunge guards | Further abnormal-exit and SMP qualification; no guarantee of complete recovery |
| Discovery | DNS-SD publication, browsing and change monitoring; optional builds without DNS-SD | Multiple interfaces |
| Security | Per-tool exposure, strict input checks, optional TLS, verified client and static Bearer authentication on hosted AROS | OAuth evaluation, multiple tokens, TLS on m68k, effect-based policy |
| Transports | HTTP; experimental bounded legacy SSE resumption and stdio framing/DOS pipe fixtures | Remaining stage D work: managed stdio, Exec and native WS/WSS bindings and qualification |
| Native components | Provisional `mcp.library`, `mcptls.library` and supporting programs | Stable public SDK and ABI, system provider |

The async and managed client work has hosted x86_64 and emulated m68k evidence within the recorded scope. Stage D expansion is paused; experimental transport fixtures are not a claim of complete transport support. See [client execution and transports](docs/client-execution-and-transports.md) and [current state](AI_context/current_state.md).

## Interoperability and validation

Reference integrations exercise the architecture rather than define its scope:

- Claude Code, the Python and TypeScript MCP SDKs, and the OpenCode engine have exercised the AROS server.
- [OpenCode4Aros](examples/opencode4aros/README.md) demonstrates both directions, direct HTTP access and the port-specific WebSocket bridge, dynamic discovery and management of multiple servers. Both pilot phases are complete within their documented scope.
- [ARDA](AI_context/research/2026-12-05-arda.md) demonstrates native diagnostics, explicit exposure and network discovery.
- CAMD and ARexx provider trials exercise different native execution and lifecycle requirements.
- [AROS Agents](https://github.com/JJDSNT/aros-agents) D4 demonstrates composition with the native client and deferred inbound operations within its accepted hosted x86_64 loopback scope ([consumer evidence](docs/consumer-integration-review.md)).

Host tests, native fixtures, lifecycle models and interoperability checks provide evidence for specific contracts. Official conformance tooling has been run for both protocol revisions; remaining failures are tracked, and full conformance is not claimed.

## Security and operational boundaries

The supplied server programs default to loopback and require TLS or an explicit laboratory override for off-loopback plaintext. This application-level policy is not a claim that every library consumer enforces the same rule. TLS and authentication are separate from discovery and exposure. Native shared address space prevents these controls from being a general-purpose sandbox.

### Authentication

An endpoint can require a static Bearer token, over TLS ([ADR 015](docs/adr-015.md)):

```
mcpserver EXPOSE list_volumes LISTEN 0.0.0.0 HOST 192.168.1.20 TLSCERT ec.crt TLSKEY ec.key TOKENFILE ENVARC:mcp.token
```

- The token is the first line of `TOKENFILE` (16 to 256 characters of `A-Za-z0-9-._~+/`, `=` at
  the end). It is never given on the command line, where `Status` would show it, and never printed.
- A request without it gets `401` with `WWW-Authenticate: Bearer` before any tool, route or method
  is considered.
- A token over plaintext is refused at start; `PLAINAUTH` allows it for a lab.
- **The supplied server programs keep plaintext HTTP on loopback by default.** Off loopback a server needs TLS, or `LABPLAIN`, an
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

### Known limitations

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


## AROS Sapience

AROS MCP is part of the [AROS Sapience](https://github.com/JJDSNT/aros-sapience) ecosystem. Its responsibility is capability interoperability, not inference, model management, workflow composition or agent cognition. It remains independently usable without those components.

## Building and testing

`make test` builds and runs the host tests; [test benches](docs/test-benches.md) lists the others
(hosted AROS and emulated m68k). `tools/build-aros.sh OUT` cross-builds the programs, once per SDK:
an AROS binary runs only on a system built from a matching SDK, and each `$VER` is stamped with
the target, task layout and library-base convention it was built for. Options: `AROS_RTLIB`
(instead of `-lgcc`), `AROS_NODNSSD=1` (no DNS-SD headers), `AROS_CFLAGS`, `AROS_BUILD_ID`.

## Documentation

- [Architecture](docs/architecture.md), [native library](docs/mcp-library.md), [system integration](docs/system-mcp.md)
- [Decisions](docs/decisions.md), [provider model](docs/provider-model.md), [provider exercises](docs/provider-exercises.md), [operation lifecycle](docs/operation-lifecycle.md)
- [Client execution and transports](docs/client-execution-and-transports.md), [discovery](docs/discovery.md), [security](docs/security.md)
- [OpenCode interoperability](docs/opencode-interoperability.md), [reference implementation](examples/opencode4aros/README.md), [use cases](docs/use-cases.md)
- [Portability](docs/portability.md), [validation](docs/validation.md), [test benches](docs/test-benches.md)
- [Research](docs/research.md), [roadmap](docs/roadmap.md), [current development state](AI_context/current_state.md)

## License

[MIT license](LICENSE).
