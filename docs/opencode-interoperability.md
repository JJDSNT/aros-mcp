# OpenCode-first interoperability and transport research

Direction recorded 2026-12-06. Deliver practical value to OpenCode4Aros as the immediate interoperability priority, without making the port a dependency or shaping the core around a single application. This is a planned workstream, not a claim of implemented support.

## First deliverable

Pin [OpenCode4Aros v0.8.2](https://github.com/Ashahell/Opencode4Aros/releases/tag/v0.8.2) and [engine v2.4.5](https://github.com/anomalyco/opencode/tree/v2.4.5). A supplied static source audit identifies oc_ws and generated ticket/attachment routes, but no production client-MCP responder. Verify this independently against the pinned sources and runtime tests; maintainer feedback is welcome but not a prerequisite. The engine is the MCP client inside an outbound WebSocket opened by the AROS application. See [engine handler](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/server/src/handlers/mcp.ts) and [reference responder](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/client/src/mcp.ts).

**Source of the port** (checked 2026-12-06): the repository holds only `LICENSE` (MIT) and `README.md`; the source is the v0.8.2 release asset `OpenCode-0.8.2-src.tar.gz` (987 748 bytes, sha256 `b8c960abf11db73ad8e913d59740050a947be3613ee37527272f06358c7b2eeb`, matching the digest GitHub publishes). v0.8.1 has no source archive. In the archive the `upstream` submodule (the engine, `anomalyco/opencode`) is empty and no engine commit is recorded; its `PLAN.md` says the build moved to upstream v2.4.5 on 2026-12-05, so the engine is pinned separately at that tag. The archive carries `ocore/src/oc_ws.c` (one WebSocket on its own task, used for the PTY and client MCP) and generated routes including `GET /api/mcp`, `PUT /api/experimental/mcp/{server}` and `/api/experimental/client-mcp[/token]`. Reading only, nothing built or run yet. Step 1 (the contract from the pinned engine, SDK and port sources, static) is in [the contract note](../AI_context/research/2026-12-06-opencode-client-mcp-contract.md). Step 2's diagnostic milestone ran against the engine v2.4.5 binary with a host responder and a local fake model: 33 checks, 0 failures ([step 2 note](../AI_context/research/2026-12-06-opencode-attach-step2.md), `make test-opencode`). The engine offers attached tools through Code Mode (`execute`), sends `notifications/cancelled` on interrupt, and reports a call lost with its connection as an unknown tool. O3 to O5 are done ([note](../AI_context/research/2026-12-06-opencode-o3-o5.md), [example](../examples/opencode/README.md)): our own bridge on hosted AROS (`mcpattach`, Zune) carries engine calls to a native tool through mcp.library, and the engine is also the client of the AROS endpoint directly.

1. Establish the technical client-MCP contract independently from the pinned port and engine sources; verify versions, authentication and session location. No maintainer confirmation or approval is required to develop and validate our own prototype.
2. Isolate the attachment: use existing oc_ws with a fixed catalog and deterministic read-only test tool. Verify initialize, ping, tools/list, tools/call, initialized notification, catalog acceptance and removal on disconnect. Compare against the upstream reference responder.
3. Replace the test tool with an explicitly selected native aros-mcp tool using Call* over loopback. Demonstrate invocation from the engine and visible result in Zune without inbound routing to AROS. Keep work off the UI task.
4. In parallel, validate direct Streamable HTTP with the same tool as an independent control. Record the tested era and expand the interoperability matrix separately.
5. Deliver a small reproducible example with pinned library revision and experimental headers; defer stable SDK/ABI until evidence. Keep ticket, location, reconnect and UI logic outside mcp.library. Present the working example to the port maintainer when ready; collaboration is optional and does not gate our work. No changes to its repository without agreement.

## Phases (scope widened 2026-12-06)

The workstream explores both roles of mcp.library: server and client. It does not replace what
the engine already does: its remote MCP client, OAuth, configuration and Code Mode stay its own.
It is not conditioned on aros-websockets or on the TLS consolidation, which are tracked
separately. The five steps above are O1 to O5.

**Phase 1: AROS as an MCP server for the engine** (O1 to O5, [ISSUE-0023](../AI_context/issues/ISSUE-0023.md))

| Step | What | Status |
|---|---|---|
| O1 | The client-MCP contract from the pinned sources | Done, static ([note](../AI_context/research/2026-12-06-opencode-client-mcp-contract.md)) |
| O2 | An isolated attachment | Done on the host, 33 checks ([note](../AI_context/research/2026-12-06-opencode-attach-step2.md)) |
| O3 | A native tool through `Call*` over loopback, asynchronous, the window never blocked, cancel into mcp.library, effects kept, no replay | Done on hosted AROS, 13 checks (`mcpattach`) and 6 (the port's own app, patched); host bench 24 checks under ASan/UBSan and under TSAN. The WebSocket is the port's `oc_ws` over contrib's libcurl. |
| O4 | Direct Streamable HTTP control | Done on hosted AROS, 37 checks over legacy, auto and 2026-07-28. `auto` negotiates modern: the endpoint's era counters ([ADR 014](adr-014.md)) show 0 legacy requests on a dual endpoint, and `NOLEGACY` independently. Found and fixed: a query in the request target gave 404. Found and recorded: legacy `notifications/cancelled` is not acted on (ISSUE-0022). |
| O5 | A reproducible reference implementation, pinned | Done: [examples/opencode4aros](../examples/opencode4aros/README.md), with server, patches to the port's Zune app, client scope, deps and benches ([note](../AI_context/research/2026-12-06-opencode-o5-reference.md)) |
| O5.1 | Follow-up from a downstream user's requests ([ISSUE-0025](../AI_context/issues/ISSUE-0025.md), [note](../AI_context/research/2026-12-06-opencode-o51.md)) | **Closed 2026-12-06** (approved; remaining limitations in ISSUE-0025): the app unattended (7 checks); native era independent of the engine's; two clients in one location; cancel at both pre-send points made deterministic by bench-only gates; WSS on the engine leg (curl verifying a CA) and TLS on the native leg. Host 27 checks (ASan, TSAN), hosted AROS 24. m68k: builds, refuses at start for want of entropy (3 checks). Authentication ([ADR 015](adr-015.md), accepted and implemented): direct mode uses Bearer over TLS on the endpoint, which the engine sends from `headers` (tested against `mcpserver` on hosted AROS). The bridge pairs with the engine instead of holding its password; a 401 stops it. The per-connection ticket was evaluated, not adopted ([evidence](../AI_context/research/2026-12-06-opencode-auth.md)). Two TLS stacks in the bridge: [evaluation](../AI_context/research/2026-12-06-bridge-crypto-duplication.md). |

**Phase 2: AROS as an MCP client front end for the engine** (O6 to O10, [ISSUE-0024](../AI_context/issues/ISSUE-0024.md))

| Step | What |
|---|---|
| O6 | Discovery of MCP servers by DNS-SD through mcp.library (`McpFind`) |
| O7 | One list in Zune of the servers the engine knows (`GET /api/mcp`) and those AROS discovers, with their origins kept distinct |
| O8 | Connecting, disconnecting and managing native servers: directly through the engine's runtime routes, or bridged |
| O9 | The engine using tools of remote MCP servers through mcp.library (the bridge as a client front end) |
| O10 | Validation of both directions: TLS, dual-era, discovery, cancellation, connection recovery |

Phase 2's scope is in [examples/opencode4aros/client](../examples/opencode4aros/client/README.md); its feasibility and contracts are assessed in the [O3 to O5 note](../AI_context/research/2026-12-06-opencode-o3-o5.md#phase-2-o6-to-o10-feasibility-and-contracts):

- **Two paths, chosen by reachability.** In the direct path the engine dials the server. In the
  bridged path the attachment goes through mcp.library.
- **Ownership.** DNS-SD, TCP/IP and TLS keep their native owners. The engine keeps its features.
  WebSocket belongs to aros-websockets once it exists.
- **mcp.library learns nothing of OpenCode.**
- **Runtime additions are re-applied by the front end.** The engine keeps them only until it
  restarts.
- **The O3 call semantics hold** for every bridged server.

### Pilot contract and acceptance

The supplied static audit reports that engine v2.4.5 defaults to legacy MCP for attached targets; the controlled local HTTP endpoint can use modern MCP. These are independent negotiations. Verify the actual pair; full dual-era validation is not a technical prerequisite for this pilot.

Distinguish WebSocket upgrade, accepted catalog and completed tool invocation. The audit reports attachments are absent from GET /api/mcp, so the existing Zune panel is not proof of attachment readiness. Reserve explicit instance names and test collision/shadowing and two clients in one location.

Follow the pinned reference client's location[directory] URL and actual authentication mode; do not assume the generated ordinary GET wrapper implements upgrade. If tickets are required, bind them to name/location/workspace as applicable and obtain a fresh ticket per reconnect. Use verified authenticated WSS outside isolated laboratory tests.

Map incoming IDs and socket generations to bounded Call* turns. Test ping during slow calls, overlapping requests, cancellation, timeout, malformed messages and disconnect/reconnect. Preserve JSON-RPC errors, tool isError and unknown transport effect as distinct outcomes; cancellation is not rollback. Never replay effectful calls automatically. Copy or consume CallAnswer before its handle is reused. Measure loopback serialization, catalog lookups, connections and memory. Freeze the selected catalog per connection initially; do not promise transparent metadata, resources, progress or catalog notifications. Session metadata is correlation, not local authority; discovery and loopback are not authorization.

Acceptance: a read-only native tool reachable only from AROS is invoked through the pinned engine attachment, result visible in Zune, with catalog removal and no replay demonstrated on connection loss. The minimal responder is a diagnostic milestone, not the final delivery.

## General transport evolution

Extend ISSUE-0019 research to a generic external message ingress/egress contract shared by HTTP, stdio, Exec IPC and optional WebSocket adapters. Preserve endpoint/provider ownership, bounded workers, asynchronous completion, era negotiation, cancellation and effect status. Separate message framing, connection lifecycle and protocol semantics; HTTP headers are not universal metadata. Carry validated authority/origin, era, correlation ID, deadline, cancellation, buffer ownership and response destination across the shared boundary. Share lifecycle contracts, not necessarily loops or session structures: EOF, task death and socket close differ. No second dispatcher. Avoid requiring sockets for local IPC. Prototype before freezing ABI; the OpenCode demonstration need not wait for this abstraction.

Target full optional WS/WSS client and server support as a custom MCP transport, not a standardized MCP binding. Investigate existing AROS implementations, [Wslay](https://github.com/tatsuhiro-t/wslay) (MIT, framing independent of I/O; handshake separate), [libcurl](https://curl.se/libcurl/c/libcurl-ws.html), libwebsockets and a minimal native implementation. Pin versions, audit licenses/dependencies, compare hosted and m68k footprint and latency before selecting code or packaging. The independent [aros-websockets](https://github.com/JJDSNT/aros-websockets) incubation project targets a reusable websocket.library; implementation and ABI remain subject to research and evidence. Keep unused transports unloaded where practical.

RFC 6455 acceptance: handshake and upgrade validation, masking and fresh unpredictable client keys (including plaintext WS), fragmentation, UTF-8, control frames, ping/pong, close, bounded message size/backpressure and failure recovery. WSS requires verified TLS and adequate entropy; never downgrade or substitute predictable randomness. Test independent peers, malformed frames and fuzzing. Existing m68k entropy limitations remain blockers for affected roles. See [RFC 6455](https://www.rfc-editor.org/rfc/rfc6455), [MCP transports](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports).

## Sequencing

Continue dual-era to completion without interruption; it is an independent workstream, not a technical gate for the pilot. Prioritize the minimal attachment responder and native tool demonstration, with HTTP control in parallel, over full native WebSocket implementation. General transport contract, stdio, Exec and WS/WSS remain complementary follow-on work, with ordering determined by evidence. Existing security and lifecycle gates remain in force. agents.library remains independent; reusable transport components may be evaluated by either project without mandatory dependencies. WebSocket infrastructure is incubated separately in aros-websockets; it is not an MCP/agents integration repository or a prerequisite for this pilot.

Evidence status:

- The static audit has been checked independently.
- The attachment ran against the pinned engine (step 2).
- Phase 1 ran on hosted AROS: the bridge with its Zune window and inside the port's own app, and
  the direct control (O3 to O5).
- Run since: WSS on the engine leg (behind a TLS front), two clients in one location, authentication (ADR 015). Not possible: a bridge on m68k (no entropy).
- Phase 2: plan updated, under review, not started (ISSUE-0024).
- The maintainer's exact priority remains unconfirmed but is not a blocker.
