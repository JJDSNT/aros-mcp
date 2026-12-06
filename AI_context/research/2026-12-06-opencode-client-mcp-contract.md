# OpenCode pilot, step 1: the client-MCP attachment contract (from pinned sources)

2026-12-06. Step 1 of [opencode-interoperability.md](../../docs/opencode-interoperability.md):
the contract read independently from the pinned sources. Static reading; **checked at runtime in [step 2](2026-12-06-opencode-attach-step2.md)** (33 checks,
0 failures; the open points below are answered there).

## Pinned sources

| what | pin |
|---|---|
| engine | `anomalyco/opencode` tag v2.4.5, commit `891bb1ba27226896e237752663fa4d9e5067ed1d` (2026-12-04) |
| engine binary (for step 2, not run) | release asset `opencode-linux-x64.tar.gz`, sha256 `51a439e5522d4dd05c2ac8e97cf3cfddeffdc3d4116f644acb901741d940fdff` (GitHub publishes no digest for it) |
| engine's MCP SDK | `@modelcontextprotocol/client` 2.4.0 and `@modelcontextprotocol/core` 2.4.0 (npm, read only) |
| port | Opencode4Aros v0.8.2, `OpenCode-0.8.2-src.tar.gz`, sha256 `b8c960ab…6b2eeb` (see the pilot document) |

Engine files: `packages/server/src/handlers/mcp.ts` (the endpoint), `packages/protocol/src/groups/mcp.ts`
(route and query schema), `packages/core/src/mcp/socket-client.ts` (framing),
`packages/core/src/mcp/index.ts` (`attach`, `detach`), `packages/core/src/mcp/client.ts` (handshake,
timeouts, `callTool`), `packages/server/src/{cors,auth,location}.ts`,
`packages/server/src/middleware/authorization.ts`, `packages/core/src/pty/ticket.ts`; the
reference responder `packages/client/src/mcp.ts`.

## Roles and route

The AROS application opens an **outbound** WebSocket and is the **MCP server**; the engine is the
MCP client. Nothing dials into AROS.

    GET {base}/api/experimental/client-mcp?name=NAME[&location[directory]=DIR][&ticket=T]   (upgrade)

- `name`: `[a-zA-Z0-9_-]+` (schema-checked); the model sees the tools as `NAME_TOOL` (reference
  responder's documentation).
- Marked experimental in the route's OpenAPI text: "may change without compatibility guarantees".
- The port's generated `oc_api` has an ordinary GET wrapper for this route (`experimental.mcp.client`,
  success `Boolean`): it does not perform the upgrade; `oc_ws` must be used.

## Location

`location[directory]` query, else the `x-opencode-directory` header (URI-decoded), else **the
engine process's working directory** (`requestRef`). The directory is a path **on the engine's
host**, not an AROS path; it selects the Location whose sessions see the tools.

## Authentication and origin

- If the server has no password (`ServerAuth.required` false), no credential is asked for.
- With a password (username always `opencode`): `Authorization: Basic base64(opencode:PASSWORD)`,
  or the query `auth_token=base64(opencode:PASSWORD)`, or a same-origin session cookie. Failure: 401.
- Or a **single-use ticket**, which replaces the credentials: `POST
  /api/experimental/client-mcp/token?name=NAME[&location[directory]=DIR]` with header
  `x-opencode-ticket: 1` (itself subject to the normal authorization), answer `{ticket,
  expires_in}`; TTL 60 s; consumed on use; bound to name, directory and workspace. A wrong or used
  ticket: 403. One fresh ticket per reconnect.
- `Origin`: absent is accepted; otherwise it must be the same host or in the CORS allow-list, else 403.
  A native client sends no Origin.
- `oc_ws` already supports extra headers and Basic auth in the handshake, and a CA file for wss.

## Framing and era

- One JSON-RPC 2.0 message per **text** frame, JSON, **no batching**; binary frames are decoded as
  UTF-8. A frame that is not valid JSON-RPC is reported and the connection stays open. Frames
  before the client starts are buffered in order.
- Era: attached targets default to `"legacy"`: a plain `initialize`, **no `server/discover` probe**
  (`negotiation()` returns no options for legacy). The SDK core 2.4.0 offers
  `LATEST_PROTOCOL_VERSION` **2025-11-25** and supports 2025-06-18, 2025-03-26, 2024-11-05,
  2024-10-07. The reference responder echoes the offered version. Our legacy server code (ADR 013)
  answers 2025-11-25, which matches.
- Client capabilities sent: `roots` (it answers `roots/list` with the directory as a file URL), and
  `elicitation` when configured. The responder need not use either.

## Sequence the engine runs (attach)

1. `initialize` → the responder's result (`capabilities.tools`, `serverInfo`), startup timeout 30 s.
2. `notifications/initialized`.
3. `tools/list`, as part of the attach: the attach fails if it fails. Then the tools are registered
   and a ToolsChanged event is published.
4. Later: `tools/call` with `params._meta` carrying `ai.opencode/sessionID` (when a session issued the
   call) and a `progressToken` (the engine passes an `onprogress` callback only to get one); execution
   timeout **10 minutes** for attached targets. `ping` may arrive at any time.
5. `notifications/tools/list_changed` from the responder makes the engine list again (bounded at 5 s).

A failed attach closes the socket with **1011 "attach failed"**. The engine's `listed` tool
definition omits `outputSchema` on purpose, so a result that breaks its own schema is not failed.

## Lifecycle

- **Not listed**: attachments are internal, "never listed, never reconciled against config"; `GET
  /api/mcp` does not show them, so the port's MCP status panel is no proof of attachment.
- **Stacking**: several connections under one name stack; the most recent live one serves the tools.
  When the top one closes, the next one lists its tools again (5 s bound) and keeps its stored list on
  timeout.
- **Shadowing**: an attached client's tool shadows a configured server's tool of the same name.
- **Close**: the tools disappear with the socket (detach, ToolsChanged). Nothing is replayed; a
  reconnecting client starts a fresh MCP session (`socket-client.ts`).
- The reference responder reconnects with backoff 500 ms to 10 s, reset only after
  `notifications/initialized`; answers `-32601` for an unknown method, `-32602` for an unknown tool, and
  a thrown handler as a result with `isError: true`.

## The port (0.8.2)

No application code opens the client-MCP route; only `oc_ws` exists (a WebSocket on its own task, two
bounded queues: 256 messages, 4 MiB per message, close 1000 with `close_normal`, connect timeout 5 s,
`oc_ws_http_status` to tell 401 from a dead server). This confirms the maintainer's supplied audit:
no production client-MCP responder.

## Open at step 1 (answered in step 2)

- That the actual handshake matches the above against the v2.4.5 binary (version offered, capabilities,
  the order of `notifications/initialized` and `tools/list`).
- Whether the SDK sends `notifications/cancelled` when a call times out or is aborted (not settled by
  reading the bundled SDK).
- How a `tools/call` can be driven without a model provider (the engine calls tools on a model's
  request); a fake or local provider, or the engine's own test harness, is needed for a deterministic
  check.
- The catalog's visibility to sessions after attach, and its removal on disconnect.
