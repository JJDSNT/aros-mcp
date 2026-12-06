# OpenCode-first interoperability and transport research

Direction recorded 2026-12-06. Deliver practical value to OpenCode4Aros immediately after dual-era validation, without making the port a dependency or shaping the core around a single application. This is a planned workstream, not a claim of implemented support.

## First deliverable

Pin [OpenCode4Aros v0.8.2](https://github.com/Ashahell/Opencode4Aros/releases/tag/v0.8.2) and [engine v2.4.5](https://github.com/anomalyco/opencode/tree/v2.4.5). A supplied static source audit identifies oc_ws and generated ticket/attachment routes, but no production client-MCP responder. Confirm this with the maintainer and reproduce against the pinned sources. The engine is the MCP client inside an outbound WebSocket opened by the AROS application. See [engine handler](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/server/src/handlers/mcp.ts) and [reference responder](https://github.com/anomalyco/opencode/blob/v2.4.5/packages/client/src/mcp.ts).

1. Baseline: validate remote Streamable HTTP with a read-only AROS tool, both eras where supported, then invoke it through the Zune session. This proves interoperability but does not itself close the client-MCP gap.
2. Priority value: prototype an optional client-MCP adapter using existing oc_ws/WSS and mcp.library Call* against a loopback endpoint. The engine must not need inbound access to AROS. Confirm initialize, ping, tools/list, tools/call and notifications against the pinned engine contract; preserve IDs, schemas, errors and results. Keep calls off the UI task. Explicitly select tools and endpoints; no automatic exposure of discovered services.
3. Demonstrate a tool accessible only from AROS, invoked by the engine through the attachment, with visible result in Zune. Test disconnect, reconnect, cancellation, timeout, malformed messages, concurrent IDs and no automatic replay of effectful calls. Bound queues and memory. Use authenticated WSS outside an isolated laboratory; do not treat loopback, discovery or session IDs as authorization.
4. Offer the maintainer a small integration example and version-pinned SDK/header contract. Keep OpenCode-specific ticket, location, socket lifecycle and UI logic outside mcp.library. Prefer collaboration in the port; no changes to its repository without agreement.

## General transport evolution

Extend ISSUE-0019 research to a generic external message ingress/egress contract shared by HTTP, stdio, Exec IPC and optional WebSocket adapters. Preserve endpoint/provider ownership, bounded workers, asynchronous completion, era negotiation, cancellation and effect status. Separate message framing, connection lifecycle and protocol semantics; HTTP headers are not universal metadata. No second dispatcher. Avoid requiring sockets for local IPC. Prototype before freezing ABI; the OpenCode demonstration need not wait for this abstraction.

Target full optional WS/WSS client and server support as a custom MCP transport, not a standardized MCP binding. Investigate existing AROS implementations, [Wslay](https://github.com/tatsuhiro-t/wslay) (MIT, framing independent of I/O; handshake separate), [libcurl](https://curl.se/libcurl/c/libcurl-ws.html), libwebsockets and a minimal native implementation. Pin versions, audit licenses/dependencies, compare hosted and m68k footprint and latency before selecting code or packaging. A generic reusable WebSocket component is a candidate, not a new repository or ABI commitment. Keep unused transports unloaded where practical.

RFC 6455 acceptance: handshake and upgrade validation, masking and fresh unpredictable client keys (including plaintext WS), fragmentation, UTF-8, control frames, ping/pong, close, bounded message size/backpressure and failure recovery. WSS requires verified TLS and adequate entropy; never downgrade or substitute predictable randomness. Test independent peers, malformed frames and fuzzing. Existing m68k entropy limitations remain blockers for affected roles. See [RFC 6455](https://www.rfc-editor.org/rfc/rfc6455), [MCP transports](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports).

## Sequencing

Finish dual-era; prioritize OpenCode baseline and attachment demonstration over full native WebSocket implementation. General transport contract, stdio, Exec and WS/WSS remain complementary follow-on work, with ordering determined by evidence. Existing security and lifecycle gates remain in force. agents.library remains independent; reusable transport components may be evaluated by either project without mandatory dependencies. No new repository planned.

Evidence status: static audit supplied by maintainer, no independent execution or confirmed maintainer interpretation of the gap yet.
