# Consumer integration review and proposed sequence

2026-12-08 · Maintainer approved the consumer-first checkpoint · MCP code baseline
`b8e30b7` · aros-agents source `ec9474e43fe3425f80c47245487519032abe5d78` ·
OpenCode engine v2.4.5 and the checked-in OpenCode4Aros examples.

## Approved priority

The maintainer accepted aros-agents D4 within the hosted x86_64 loopback
profile at `4e9bdb9` (acceptance record `296a99d`). D4 required no functional
MCP changes. The strategic priority is now aros-inference E5. Keep MCP at
`b8e30b7` for functional work. The OpenCode options below remain for later
review. Transport expansion and public ABI stabilization remain
suspended. [D4 acceptance](https://github.com/JJDSNT/aros-agents/blob/296a99d/docs/d4-qualification.md)

## Checkpoint and scope

Pause D expansion at `b8e30b7`. This revision contains the accepted A–C
behavior, bounded legacy SSE client resumption, reusable JSON messages and
pooled dispatch, and stdio framing and DOS pipe proofs in both protocol eras.
The stdio fixtures remain sequential. Their orderly owned-pipe close and
return of queued DOS packets cover neither arbitrary borrowed handlers nor
library-managed stdio cancellation and concurrent progress. Preserve the full
Stage D plan, including SSE, native stdio, Exec Message Ports, optional
stdio/Exec adaptation, and WS/WSS. Keep private vectors experimental and E
deferred. [SSE evidence](../AI_context/research/2026-12-08-stage-d-sse-resume.md) ·
[Native stdio evidence](../AI_context/research/2026-12-08-stage-d-stdio.md) ·
[Preserved transport plan](client-execution-and-transports.md#stage-d-bindings-and-qualification)

### Checkpoint regressions

- `make test test-era test-hub test-stdio-sdk check-noalloc check-plain`
  exited successfully at `b8e30b7`. This covers the existing host core,
  lifecycle, HTTP era, managed and stdio fixtures and the allocation and
  linkage checks.
- The existing `tests/aros/async.script` fixture passed 69 checks on hosted
  x86_64 with the checkpoint library and the linked peer. It exercised parent
  and child composition, progress beside a stalled peer, retention and
  release, cancel and late return, signal restoration and expunge. Reproduce
  with the SDK and staging instructions in the [stage B evidence](../AI_context/research/2026-12-08-http-async-a-b.md).
- The current checkpoint's native stdio evidence already covers hosted
  x86_64 and m68k, 150 pipe ownership checks each. This review did not
  repeat native m68k performance, SMP, independent Clang/SDK checks, Ash's
  pending validations or whole-path stack measurements. The recorded
  preexisting m68k AvailMem plateau failure remains open.
- OpenCode v2.4.5 passed `check` and `check-multi` with the existing host
  bridge, 24 checks per test and sanitizer configuration (ASan/UBSan and
  TSAN). Use `make -C examples/opencode4aros check check-multi
  OPENCODE=/absolute/path/to/opencode` with the repository's pinned fixture
  dependencies. This repeats the current integration and does not qualify a
  managed-library migration.

- The direct OpenCode v2.4.5 hosted AROS check passed **37/37** for
  Streamable HTTP against the checkpoint library. It covers runtime
  configuration, a native tool catalog and result, disconnect/reconnect,
  legacy/auto/modern era selection, and the modern-only control. One
  late legacy reply after cancel remains observable, consistent with
  ISSUE-0022. Reproduce with `run_hosted.py`, `tests/aros/ocdirect.script`,
  `OUT/lib --no-gate --trigger aros-done`, and
  `-- sh tests/opencode/run_direct_host.sh` with `OPENCODE` set to the
  pinned binary. The first run with the default readiness probe hit the
  legacy test endpoint with a modern `server/discover` and failed that
  endpoint's era counter check. The repeat omits that external probe.
  The direct check proves endpoint contact itself. This fixture uses
  lab plaintext. Direct Bearer/TLS remains covered by the historical
  [ADR 015 evidence](../AI_context/research/2026-12-06-opencode-auth.md).

## agents.library and D4

- **D1.** `AgentCreate` stores its owner and configured strategy, validator,
  authorization callback and capability. `AgentStep` makes a synchronous
  strategy decision and invokes only after passing validation and authority.
  Its effect vocabulary is applied, absent or unknown. Remote execution in
  this synchronous callback would block its owner. Retain the D1 path and
  implement optional remote work at D2's deferred boundary. [D1 source](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/src/agents.c) ·
  [Admission rules](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/src/agent_private.h)
- **D2.** `AgentAsyncSubmit` applies D1 policy, charges both member and
  endpoint credit, reserves a slot, and posts work with a context-scoped
  operation ID. `AgentAsyncCancel` records a terminal outcome immediately
  and posts cancellation separately. The slot stays charged until work and
  cancel packets return and the result is released. A late provider receipt
  can refine effect without changing the terminal outcome. The owner waits
  on an Exec signal and pumps a bounded number of messages. MCP wake and
  drain can join that owner loop. The adapter needs its own bounded mapping
  of agent operation ID, provider generation/serial, and MCP context/ID.
  Each deferred agent has one endpoint binding; multiplexing inbound and
  outbound work over that binding is a D4 design obligation. [D2 source](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/src/async.c)
- **D3.** The optional cognition component stages copied fragments or
  tensors, tracks a native request and the D2 packet, and pumps inference
  receipts and typed results. Its effect and output are recorded independently
  of the agent's terminal vote. It provides a concrete precedent for an
  optional integration module with one owner and an external asynchronous
  library. A cognitive result proposes an action. D4 still needs allowlisting,
  validation and authorization before MCP send, plus separate provenance and
  result interpretation. [D3 source](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/src/cognition.c) ·
  [D3 qualification](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/docs/d3-acceptance.md)
- **D4.** The suspended draft used a consumer runner to wrap blocking
  `McpCallRun`. The accepted B vectors 54–59 replace that requirement for a
  configured peer on the tested single-CPU HTTP profile. The MCP-owned worker
  makes progress, one credit bounds pending/retained work, and the owner
  receives a borrowed result only after native call quiescence. Inbound
  deferred providers are separate from outbound workers. The native MCP
  fixture runs parent, child and independent work while another peer stalls,
  and returns a late inbound loan. It establishes feasibility of MCP
  composition but does not exercise a D2 binding or a D3 action. No missing
  transport or new MCP ABI is established as a prerequisite to the first
  loopback, read-only, fixed-principal D4 slice. The remaining gate is
  approval in aros-agents and a real same-agent adapter proof. [Suspended D4 proposal](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/docs/d4-mcp-integration-proposal.md) ·
  [MCP vectors and contract](experimental-async-client.md) · [Composition fixture](../tests/aros/asynctest.c)

The proposed first slice uses explicit peers and one nonrecursive hop.
Only enable it for the test agent. Verify the D1–D3 baselines with no MCP
installation and with the optional adapter disabled. Reserve
outbound capacity before holding an inbound parent waiting on a child. Use
bounded drains and check all wake sources before waiting. Attempt child cancel
when the inbound loan becomes unwanted, retain both library lifetimes until
the packet and loan obligations are discharged, and release the borrowed
answer after the adapter copies it. A submitted invocation that timed out or
was cancelled after send can have unknown remote effect. Preserve D2's immediate terminal cancel and
MCP's later quiescent receipt as distinct events. An earlier terminal event in
MCP itself is a candidate only if an exercised consumer cannot preserve its
contract with that composition. MCP `MCPF_DONE`
means a JSON-RPC answer was received. D4 may map an applied effect only when
the tool contract supplies that evidence. Agent policy owns the correlation
between a parent's authority and the child's configured credentials. [MCP provider loan contract](../src/core/mcp_prov.h) ·
[Operation lifecycle](operation-lifecycle.md)

### Native D4 checkpoint

The hosted x86_64 probe with the real agents.library v3 passed 58 checks
using unchanged experimental MCP vectors. The same D2 agent held an
inbound provider loan across an outbound `tools/call list_volumes`; a
separate inbound operation on that agent progressed while a different MCP
peer was stalled. Authority denial and credit saturation refused admission.
A separate cancellation case showed immediate D2 terminal status, retained
work until returned, a late MCP loan return and clean shutdown. The
outbound tool was read-only. The cancellation case deliberately suppressed
the child before submission. It does not qualify cancellation of a D2
operation with a sent child. The probe belongs to aros-agents at
`tests/d4/mcp_probe.c`. No MCP implementation changes were needed.

The subsequent accepted D4 build integrated the bidirectional component
into agents.library v4. Hosted tests covered a successful composed response,
inbound cancellation after the child was sent, the adaptive D3–D2–MCP
path, and D1–D3 compatibility without MCP. This supersedes the first
probe's remaining D4 tasks within the scope of acceptance. Keep the
qualification limits in the accepted report. [D4 acceptance](https://github.com/JJDSNT/aros-agents/blob/296a99d/docs/d4-qualification.md)

## OpenCode

Direct Streamable HTTP already serves reachable native or other configured
remote endpoints. The v2.4.5 engine dials the MCP endpoint and can pass its
Bearer header over TLS. The existing O3–O5 and O10 evidence covers direct
calls and cancellation, TLS and discovery in the tested integrations. Keep
direct mode first for reachable and permitted endpoints. Confirm candidate
behavior with the same catalog, tool result, credentials, timeout and owner
scope rather than equating reachability with authorization.
[Direct and attached paths](opencode-interoperability.md) ·
[O10 evidence](../AI_context/research/2026-12-07-o10-results.md)

When an endpoint is reachable only from the AROS side or the engine needs
client-attached tools, `oca_link` connects outward to the experimental
`client-mcp` WebSocket route with the attachment name and directory location.
The application owns pairing, location/account scoping, catalog replacement,
engine reconnect, cancellation ID translation, and presentation. Direct
Streamable HTTP provides no evidence that those engine semantics can be
removed. Native MCP WebSocket would use its own binding and does not by
itself implement the engine's event/control API. Keep that mapping in the
adapter while it remains necessary. [Attachment link](../examples/opencode4aros/server/oca_link.c) ·
[Attachment contract](../AI_context/research/2026-12-06-opencode-client-mcp-contract.md)

There is a narrower simplification to test. The existing native
`oca_caller_lib` uses a blocking call and turn cancellation under the old
bridge scheduler. `oca_multi` follows old hub peer/catalog generations and
reconnects the affected attachment. Evaluate replacing only MCP-facing
execution, catalog and per-peer scheduling with the experimental managed
library. Keep the engine-facing control and policy in the application.
Compare B for one peer and C for multiple peers using the same test budget.
C has a two-worker minimum per group and an independent coordinator; it earns
that cost through shared execution across peers. Compare copied result sizes,
resource credits, native TLS/Bearer failure
diagnostics, stale cancellation, catalog generation changes, peer-loss
isolation and measured task/stack cost before migration. The native async
and managed TLS configurations reach the shared call path, but their
qualification and diagnostic parity remain open. The async result layout
does not carry the TLS reason or flags used by the bridge's synchronous
adapter today. Do not drop meaningful authentication or TLS diagnostics
to obtain a smaller bridge. [Current native caller](../examples/opencode4aros/server/oca_caller_lib.c) ·
[Coordinator](../examples/opencode4aros/server/oca_multi.c) ·
[Managed vectors and limits](experimental-managed-client.md)

## Shared decisions and gaps

| Concern | Present baseline | Change criterion and owner |
|---|---|---|
| Independent progress, bounds and ownership | Single-peer owner wake and one result credit in B. Stage C adds managed peers with bounded workers/queues and retained results. Inbound provider loans and cancellation already have a separate native contract. | D4 adapter owns correlation, backpressure across libraries and one-time release. OpenCode owns mapping engine IDs and catalog lifecycle to MCP peers. Add library capacity or notifications only when a bounded consumer trace demonstrates starvation or inadequate observability. |
| Authentication and authority | HTTP checks the endpoint Bearer before admission. The deferred `mcp_pcall` exposes tool, arguments, provider session, serial and time hint. It carries no authenticated remote principal. Provider generation and peer addresses are insufficient to establish one. DNS-SD announcements are untrusted. | A fixed local principal is sufficient for the isolated D4 slice. If an exercised deployment requires separating multiple authenticated subjects, evaluate an immutable issuer/scoped principal descriptor from the trusted ingress with explicit lifetime. Keep tokens private. Authorization, delegation and consent remain application policy. |
| Cancel and known effect | Inbound provider loans can become unwanted after a timeout and must still return. The async client distinguishes pre-send no effect from post-send uncertainty and publishes after local quiescence. The legacy HTTP server still lacks effective explicit remote cancellation. | D4 owns immediate agent terminal status and continued draining, even if the MCP receipt arrives later. Prioritize protocol work only if a selected cross-consumer scenario requires remote legacy cancel or if a reproduction demonstrates a correctness failure on an existing path. Never treat a tool error as proof of no effect. |
| Discovery and reconnection | `McpFind*` provides DNS-SD discovery, the endpoint has optional publication, managed peers refresh catalogs and reconnect per peer. | Start from explicit destinations. `McpFindRun` blocks for its bounded browse window; the OpenCode4Aros app already uses the optional `mcp_watch` helper for snapshots and signal-driven refresh. Consumers select authorized peers and tool exposure. Reuse native DNS-SD. Assess native registration/activation for the unmet local case. |
| Native resources and platform | B/C qualification is predominantly single-CPU and plaintext. Independent SDK, async TLS, whole-path stack, SMP, abnormal-owner behavior and the preexisting m68k memory plateau remain tracked. | Retain the known qualified profile for D4. Measure optional worker, stack, signal, buffer and catalog costs for actual consumers, and ensure independent operation with optional integrations disabled. Qualify only the extensions that the applications and deployment profiles justify. |

## ISSUE-0016 and the Exec discovery boundary

Treat `application.library`, Exec ports, task.resource, Commodities and
other native mechanisms as possible sources of presence, discovery or
activation. Separate those functions from authenticated authority,
endpoint acquisition with a valid lifetime, and provider registration.
The historical hosted `application.library` test found that a registration
could outlive its owner. `FindPort` likewise provides a lookup, with no
endpoint hold. Neither result establishes liveness or authority. Start
the Exec binding with explicitly owned endpoint handles. Check whether any
concrete use case from MCP or agents requires public discovery, activation or
a public contract for revocation. Keep optional integration and any refinements
in the native subsystem that owns them. For activation, compare a configured
DOS process launch with an existing native facility, including ownership of
the child, duplicate activation and failure/timeout. Treat task-removal
notifications as lifecycle evidence and port discovery as naming. Neither
substitutes for authorization. Use no new registry or mandatory
application.library dependency on this evidence. If the investigation identifies
no effect on public signatures, ownership, identity or lifecycle, continue it
independently of E. [ISSUE-0016 evidence](../AI_context/issues/ISSUE-0016.md)

## Original intervention proposal

1. Keep the D checkpoint and existing ABI references available. Revisit D4
   first in aros-agents using B-compatible vectors from the pinned checkpoint.
   Exercise inbound and outbound roles separately, then a same-agent parent
   and child plus an independent request. Verify stale IDs, saturation before
   send, cancellation on each side, late replies, separate result/effect,
   positive denial oracle and deterministic teardown. Add one D3
   result-to-proposal-to-tool case after the basic path works.
2. For a later review, validate OpenCode direct HTTP for reachable authorized peers
   and compare an attachment that uses the native managed client. Establish
   direct/attached scenario parity, including auth/TLS failure reasons and
   unaffected peers. These probes have separate consumer drivers and use the
   same experimental library revision. Neither requires waiting for additional
   transports. Keep aros-agents and OpenCode changes outside mcp.library.
3. Bring reproducible shared gaps back for approval. Evaluate reliable
   authenticated async HTTP and transport-independent result/lifecycle
   diagnostics first if the chosen deployments require them. Consider identity
   metadata only for demonstrated per-principal authorization. Retest the
   original behavior and both affected consumers after any intervention.
4. Resume or reprioritize D by evidence. StdIO/Exec gain priority if a
   local-only consumer needs an in-process or subprocess binding without
   TCP/IP. An OpenCode attachment by itself does not justify native WS/WSS.
   Legacy cancellation, SSE notifications/subscriptions and MRTR preserve
   their independent protocol and conformance rationale. The full Stage D
   plan and gate remain in place.
5. Return to the consolidated technical review after D and the consumer
   evidence. Recheck affected experimental contracts, including any
   ISSUE-0016 ABI findings, before proposing E. Keep ABI, SDK and AutoDocs
   stabilization behind that review.
