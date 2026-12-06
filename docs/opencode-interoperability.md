# OpenCode-first interoperability and transport research

Direction recorded 2026-12-06. Deliver practical value to OpenCode4Aros as the immediate interoperability priority, without making the port a dependency or shaping the core around a single application. This is a planned workstream, not a claim of implemented support.

## First deliverable

Pin [OpenCode4Aros v0.8.2](https://github.com/Ashahell/Opencode4Aros/releases/tag/v0.8.2) and [engine v2.4.5](https://github.com/anomalyco/opencode/tree/v2.4.5). A supplied static source audit identifies oc_ws and generated ticket/attachment routes, but no production client-MCP responder. Verify this independently against the pinned sources and runtime tests; maintainer feedback is welcome but not a prerequisite. The engine is the MCP client inside an outbound WebSocket opened by the AROS application. See [engine handler](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/server/src/handlers/mcp.ts) and [reference responder](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/client/src/mcp.ts).

1. Establish the technical client-MCP contract independently from the pinned port and engine sources; verify versions, authentication and session location. No maintainer confirmation or approval is required to develop and validate our own prototype.
2. Isolate the attachment: use existing oc_ws with a fixed catalog and deterministic read-only test tool. Verify initialize, ping, tools/list, tools/call, initialized notification, catalog acceptance and removal on disconnect. Compare against the upstream reference responder.
3. Replace the test tool with an explicitly selected native aros-mcp tool using Call* over loopback. Demonstrate invocation from the engine and visible result in Zune without inbound routing to AROS. Keep work off the UI task.
4. In parallel, validate direct Streamable HTTP with the same tool as an independent control. Record the tested era and expand the interoperability matrix separately.
5. Deliver a small reproducible example with pinned library revision and experimental headers; defer stable SDK/ABI until evidence. Keep ticket, location, reconnect and UI logic outside mcp.library. Present the working example to the port maintainer when ready; collaboration is optional and does not gate our work. No changes to its repository without agreement.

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

Evidence status: static audit supplied by maintainer, no independent execution yet. The maintainer's exact priority remains unconfirmed but is not a blocker.
