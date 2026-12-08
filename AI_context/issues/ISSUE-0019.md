---
id: ISSUE-0019
title: "More transports for mcp.library: stdio and Exec message ports"
status: ready
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-05
updated_at: 2026-12-08
blockers: []
depends_on: [ISSUE-0012]
---

# Why

Recorded at the maintainer's request (2026-12-05). Today mcp.library speaks Streamable HTTP only,
over AROSTCP. Two more transports would widen who can use an endpoint:

- **stdio**, the transport the MCP specification standardises for local servers: an agent on the
  command line (Claude Code, Codex, OpenCode and the like) starts the server as a process and
  speaks JSON-RPC over its standard input and output.
- **Exec message ports**, AROS's own way between tasks: an endpoint reachable by programs on the
  same machine without AROSTCP running at all, JSON-RPC carried in messages.

**Related work:** see the independent OpenCode pilot in [opencode-interoperability.md](../../docs/opencode-interoperability.md). This transport work does not gate that pilot.

# What

Both reuse what exists; nothing of the protocol is written twice:

- The core (`mcp_server`, `mcp_json`, `mcp_schema`, `mcp_prov`, `mcp_host`) stays transport-free, as
  it is now: it takes a message and gives an answer. A transport is how bytes reach the endpoint
  (provider-model.md: endpoint, provider and transport stay apart).
- Share bounded dispatch, provider ownership, deadlines, cancellation and asynchronous completion contracts, not necessarily identical loops, pools or session structures. Carry validated authority, era, ID, buffer ownership and response destination. HTTP headers are transport-specific; EOF, task death and socket closure have distinct delivery consequences.

## stdio

- One endpoint per process, its input and output as the transport; newline-delimited JSON-RPC as
  the specification describes, no HTTP framing, no Host or Origin checks (no network).
- On AROS a process's input and output are DOS file handles; reading them without blocking the loop
  (a reading process, or asynchronous packets) is the first design question.
- Which MCP lifecycle stdio implies in protocol 2026-07-28 (initialisation, notifications, shutdown
  when input ends) is to be read in the specification, not assumed from HTTP.

## Exec message ports

- A public port per endpoint (named, found with `FindPort()`), or a port given by the library on
  request; messages carry the JSON-RPC text and its length, the answer goes back by `ReplyMsg()`.
- Ownership as everywhere: who allocates the message and its buffers, who may free them when; a
  client that goes while its message is held (the ARexx lessons, principle 4, and L5's task-gone
  handling).
- Bounds as for HTTP: message size, messages in flight per client, deadlines, cancellation (a
  message to cancel, or the reply port gone).
- Independent of AROSTCP: an endpoint of this transport must start, serve and stop with no TCP/IP
  stack in the system.

## A stdio adapter as a bridge to Exec endpoints

To evaluate: a small program that an agent on the command line starts as its stdio server, which
forwards each message to a shared endpoint on an Exec port, so that one endpoint (one set of
providers, one policy) serves local programs and command-line agents alike. Questions: identity
and policy of the bridged client (the endpoint's decision, not the bridge's claim), cancellation
across the bridge, what happens when the endpoint goes, and whether it is better than letting the
agent speak HTTP to the same endpoint.

# Alternatives to weigh

- stdio implemented outside the library (a program that links nothing but calls the library's
  vectors), against a transport inside the endpoint.
- Exec ports with one message per request, against a session-like port per client.
- Nothing new for local programs: they can already use the library's client over loopback HTTP; the
  gain of ports is the absence of AROSTCP and of the HTTP cost (L6 numbers to compare).

# Success / failure criterion

- Success: the same tools answered over HTTP, stdio and Exec ports from one core, the trial's
  answers unchanged; an Exec endpoint served with AROSTCP not running; the official conformance
  tool's stdio checks, where they apply, run against the stdio transport.
- Failure: a second copy of request handling; a transport that bypasses the pool, its bounds or its
  cancellation; an Exec endpoint that needs bsdsocket.library.

# Approved direction (2026-12-08)

The [joint architecture proposal](../../docs/client-execution-and-transports.md) sketches
a common bounded message boundary before public vector design in ISSUE-0030. It proposes
stdio with process ownership and per-request protocol cancellation, then cooperative
Exec IPC with retained endpoint references, bounded admission and explicit message
return. Both roles reuse protocol and provider execution. Exec completion signaling
belongs to the async interface and can be used with any binding. Named ports and the
stdio-to-Exec bridge remain conditional on demonstrated ownership and authority.

ISSUE-0012 completed L1–L6. HTTP async qualification and D4 can proceed without waiting
for either local binding. Keep the ABI provisional through both binding prototypes.
Implementation follows the approved sequence. Local binding work follows the HTTP stages.

# Log

- 2026-12-05: recorded at the maintainer's request; waits for L6 of ISSUE-0012; no priority changed.

- 2026-12-06: refine generic ingress/egress research; preserve stdio and Exec scope, independent of OpenCode pilot and optional native WS/WSS research. Compare both client and server roles before public ABI selection.

- 2026-12-08: joint investigation recorded. Proposal and implementation sequence await review.
- 2026-12-08: maintainer approved the direction and sequence, and requested a review after B before C.

## Acceptance and sequencing (2026-12-08)

The maintainer accepted stages A and B at `108b600` within the demonstrated
scope and authorized C. D awaits review of C. SMP, native async TLS, whole-path
stack high-water and independent SDK qualification remain open. The unchanged
m68k call memory plateau check also failed with the same samples in the unmodified
baseline. The D4 review belongs in aros-agents.
[Scope and original artifacts](../research/2026-12-08-http-async-a-b.md)

The C candidate is recorded in [stage C evidence](../research/2026-12-08-managed-client-c.md).
Transport implementation remains at the D review boundary. The coordinator
uses a native clock and wait path separate from the HTTP execution workers.
