# Client execution and transports

2026-12-08 · Architecture and sequence approved by the maintainer · [ISSUE-0030](../AI_context/issues/ISSUE-0030.md) · [ISSUE-0019](../AI_context/issues/ISSUE-0019.md)

Integrate the reusable parts of `mcp_hub` into an optional client subsystem of
`mcp.library`. Give both single-peer callers and managed groups access to one
outbound engine. Keep the synchronous entry point for sequential callers and add a
bounded asynchronous interface whose progress belongs to MCP. Qualify the first
increment with the existing HTTP binding. Establish a provisional message and
lifetime boundary for local transports before choosing public vectors. D4 can
resume after the HTTP increment proves safe native composition.

This is a source investigation at `63b2f13` with a separate comparison against
Ash's `f5a7252`. The maintainer approved the architecture and sequence. Each implementation gate still requires its own acceptance.
[Decisions](decisions.md) · [Provider separation](adr-011.md) · [Lifecycle principles](operation-lifecycle.md)

## Current interfaces and consumers

| Boundary | Current implementation and constraint |
|---|---|
| Native access | `mcplib_priv.h` and `mcplib.c` expose private AROS vectors. TagItems configure creation. Plain calls use register-aware macros. Query, endpoint and JSON helpers share the same base. Some provider vectors exchange internal structures and callbacks. These are provisional layouts. |
| Endpoint | `McpEpCreate/AddTool/Start/Stop/Dispose/Query` configure an HTTP endpoint process. The socket owner runs the loop and a bounded pool runs plain tools. Endpoint tags cover bind, profile, TLS, Bearer and publication. Plain tool code and context must survive its workers. |
| Providers | `McpEpSessionOpen/Gen/Gone/Query`, `McpProvTake/Wanted/Answer/Close/Over/Signal/SetWake` and endpoint drain expose native deferred work. The endpoint lends storage. Session generation and request serial protect against stale return. The pool and provider ledger retain unreturned loans in quarantine. The endpoint can finish the network request while the provider still holds a loan. |
| Outbound | `McpCallCreate/Run/Turn/Cancel/Query/Answer/Dispose` (40–46). Each reusable handle owns its buffers, peer and era state. Run blocks its caller through task-local network setup, probe or initialize, optional schema lookup, requested exchange and cleanup. Turn is 64-bit and identifies the active or next run. The answer is borrowed through the next run or disposal. Query distinguishes transport status, JSON-RPC result or error, and effect disposition. |
| Discovery | `McpFindCreate/Run/Cancel/Turn/Count/Entry/Dispose` (47–53), optional `dnssd.library`, including `MCPR_NODNSSD`. Endpoint publication uses `MCPA_Publish` and related tags. O6's `mcp_disc` and `mcp_watch` maintain observations over time. A discovered record is a candidate peer. |
| Protocol | `mcp_server`, `mcp_json`, `mcp_schema` and `mcp_host` supply dispatch, value handling, validation and directory support. `mcp_client` includes both JSON-RPC and HTTP request/response code. `mcp_pool` and `mcp_prov` implement bounded execution and accounting. `mcp_loop` couples HTTP parsing, connection slots, timers, admission, dispatch and output. |
| Transport and security | `mcp_transport` in `mcp_loop.h` is a byte I/O and handshake interface over an already owned socket. TLS through `mcptls.library` opens on demand. `plat` combines clocks, wakes, locks, workers, sockets and the wait loop. AROS `plat_init` opens bsdsocket even for a hub coordinator that only schedules work. `mcp_secopt` expresses application policy for off-loopback plaintext. |

[Private vectors](../src/lib/mcplib_priv.h) · [Endpoint](../src/lib/mcplib_ep.c) · [Client](../src/lib/mcplib_call.c) · [Loop](../src/net/mcp_loop.c) · [AROS platform](../src/net/plat_aros.c) · [L1](../AI_context/research/2026-12-05-l1-library-shell.md) · [L2](../AI_context/research/2026-12-05-l2-endpoint.md) · [L3](../AI_context/research/2026-12-05-l3-sessions.md) · [L4](../AI_context/research/2026-12-05-l4-client.md)

- `mcpcall` represents a one-shot or sequential client. Preserve its direct blocking path,
  era and schema behavior. `ardamcp`, `mcpserver` and the C/D/A provider trial represent
  endpoints with different callback and deferred deployment costs. Opening an endpoint alone
  should incur zero outbound executor, hub or discovery runtime allocation.
- OpenCode direct mode runs on the engine and should remain a direct HTTP interoperability
  control. The attachment path adds engine-specific WebSocket framing, pairing, catalog naming,
  UI and reconnect policy. The older bridge has its own caller workers. O8(b)/O9 already uses
  `mcp_hub` for the remote leg through `oca_multi`. Both bridges can delegate MCP execution,
  while the engine link and application state remain with the port.
- D4 needs an optional explicit-base client and a deferred inbound provider on the existing
  D2 owner task. A fixed configured peer suffices. One inbound operation must be able to wait
  logically for an outbound child on that task while unrelated inbound and outbound operations
  progress. aros-agents owns capability binding, agent identity, authorization, parent/child
  correlation and cognition. Its suspended runner was an interface workaround.

[O8(b)/O9](../AI_context/research/2026-12-07-opencode-o8b-o9.md) · [O10](../AI_context/research/2026-12-07-o10-results.md) · [D4 handoff](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/docs/d4-mcp-outbound-handoff.md) · [D4 draft](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/docs/d4-mcp-integration-proposal.md)

## Hub integration and module boundaries

`mcp_hub.h` anticipates incorporation after validation. Its current contract has one owner,
caller-supplied memory and an exclusive worker set on a caller-supplied `plat`. `add` copies
configuration and lists immediately. `call` accepts a READY server, copies arguments and
supplies a request ID. `cancel`, `disable`, `refresh`, `remove` and `stop` control jobs and
targets. `service` advances catalog/backoff, dispatch and terminal delivery, returns the next
wait interval and invokes callbacks with borrowed strings. `info/catalog/name/bytes` expose
state and accounting. There are up to 8 peers (4 default), 16 total accepted request slots,
4 queued or running per peer, 1 running per peer by default and up to 2. Generated state and
catalog records, answer buffers, credential copies and worker stacks also have costs.
O8(b)/O9 exercised isolation and cancellation in the host suite and bridged servers on
hosted AROS. The archived host hub result is 65 checks under ASan and TSAN. Those results
cover the existing topology. The hub measured 13,512 bytes of fixed storage on
x86_64 in O9. Hosted AvailMem differences include the example's attachment, engine
link and TLS costs. Use them as whole-system observations. Current per-run timeouts
start in the caller and do not charge admission queue time. The service pump releases
each completed caller lane only after delivering its borrowed result. A delayed
pump can therefore stall dispatch as well as delivery.

`mcp_hub_lib.c` keeps one private call per peer/lane, reserves its turn via
`McpCallTurn`, invokes `McpCallRun` in a worker and reads the result after return.
`mcp_hub_host.c` instead adapts the linked client. Thus the hub supplies queueing, policy,
multi-peer lifecycle and delivery. The caller already supplies wire execution and the
winning outcome. Retain the admission, per-peer bounds, generation, catalog and state
machines and test them through a compatibility adapter. Consolidate status codes and
credential ownership internally. Avoid a library calling its own public vectors through a
global base. Audit `calloc/free` and libc calls before moving any code into the CRT-free
library. Use existing native allocation and lock primitives and keep the POSIX adapter for
host tests. Preserve the project's MIT notices and track optional dependency licenses and
versions with their existing build recipes.

| Proposed responsibility | Placement and cost boundary |
|---|---|
| Native facade | Thin access vectors, opaque handles, validation, reference accounting and capability/version query. Retain existing vector order during experiments. Expose explicit-base SDK bindings for sibling libraries. |
| Outbound engine and executor | One protocol runner usable directly by a sequential caller and through lazy, bounded MCP-owned workers for async callers. Extract only the required scheduler, clock and wake dependencies from `plat`. The execution owner controls task-local sockets and timers. |
| Managed peers | Optional hub directory, fair admission, catalog refresh, per-peer policy and backoff on the same executor. A single-peer async client skips catalog management unless requested. A managed group should have one bounded coordinator or equivalent service within its executor, with timer-driven progress. Opt-in worker and coordinator limits must add up across contexts on one library base. Consumer drain handles notification delivery only. No consumer `plat_select` or mandatory app tick. |
| Inbound work | Endpoint admission, provider loans and quarantine remain independent of outbound execution. Share lifecycle primitives where the contracts match. The inbound pool must not be held while a deferred provider waits on the outbound executor. |
| Protocol and bindings | Keep schema and dispatch shared. Separate JSON-RPC, wire version and per-request identity from binding I/O. Leave TLS below HTTP, and load local binding code only where needed. |
| Publication and discovery | Keep DNS-SD with `dnssd.library` and explicit endpoint publication controls. Keep application registry research in ISSUE-0016. An Exec endpoint can use explicit local configuration or cooperative rendezvous. Avoid merging catalog, discovery, registration and authorization. |

`capability-layer.md` shows neutral operation ownership in the pool/provider layer and
MCP-specific semantics in tool descriptions, JSON values and directory output. D4 can
consume neutral lifecycle concepts while keeping its own typed capability and authorization
rules. OpenCode, ARDA and the native provider trial justify sharing existing mechanisms.
A separate general-purpose capability ABI needs evidence from another protocol or native
use case with concrete mismatches.
[Capability assessment](capability-layer.md) · [Hub contract](../src/net/mcp_hub.h) · [Hub implementation](../src/net/mcp_hub.c) · [Native adapter](../src/app/mcp_hub_lib.c)

Start with internal modules and lazy allocations. Compare linked profiles, optional
private companion modules with explicit lifetime holds, and a monolithic text image.
L6 measured 83,045 hosted and 69,382 m68k bytes of library text and showed that a single
m68k server costs more resident code through the monolithic library, while several
coexisting consumers can benefit. Lazy allocation alone leaves that text cost. Split
packaging only where equivalent workloads show a net benefit after base, loader,
relocation and dependency costs. Keep TCP/IP, TLS, discovery and bridge dependencies
separate. Reuse a worker's task-local network setup across runs only after measuring the
L6 2–4 ms client overhead on m68k and proving deadline, stale wake and teardown correctness.
Network context reuse and connection reuse are separate experiments.
[L6](../AI_context/research/2026-12-05-l6-cost.md)

## Provisional operation and notification contract

1. Open an explicit client context with budgets and, optionally, a wake registration.
   Bind a peer through a tagged transport configuration and expose an opaque peer handle.
   Submit bounded method/argument bytes and a duration. Synchronous execution uses the
   same protocol path directly. Async submit returns an operation identity or an immediate
   refusal. Reserve queue, operation and terminal/result storage before acceptance so a
   full consumer queue cannot drop a completion. Admission failure has no effect and
   creates no completion record. Limit retained bytes separately from active execution. For B, compare copying
   the bounded answer once to reserved operation storage with transferring ownership
   of that answer buffer. Holding the execution lane until an application drains
   repeats the hub's backpressure coupling. Keep the compatibility adapter's
   borrowed view valid through its dispatch and release afterward.
2. Use a generation plus slot/serial (or equivalent non-repeating identity scoped to the
   context) for async operations. Keep it separate from JSON-RPC IDs, transport
   incarnations, hub catalog generations and provider serials. Reject stale cancel,
   release and delivery after reuse. Use an absolute monotonic internal deadline from
   admission, including queue, setup, handshake, negotiation, schema and call. Permit
   ordinary transport control traffic according to its binding. Never replay a submitted
   invocation. Document the current HTTP runner's limited read-only era/catalog fallback
   separately from operation replay.
3. Serialize decision, send/commit boundary and cancellation. Before any requested
   invocation can reach the peer, cancellation can prove effect none. After a partial or
   possible send, report unknown unless protocol evidence proves refusal or supplies an
   answer. Preserve current conservative RUNNING cancellation for legacy callers until
   the boundary is proven. A correlated JSON-RPC answer carries result/error kind independently
   of local outcome. Answered (historical `MCPF_DONE`) proves receipt of a response and leaves
   domain effect and tool success to its contents. Consume late replies internally
   without replacing the terminal result or attributing them to a subsequent call.
4. A local terminal decision, delivery, result release, worker/adapter quiescence and
   peer effect are independent. First async HTTP candidate can enqueue its sole terminal
   record after the runner has cleaned up and returned. Record cancellation immediately
   and measure notification latency under slow cleanup. Bindings with an outstanding
   loan may deliver earlier if the API also exposes pending quiescence and keeps the
   relevant resource charged. A taken result stays immutable through explicit release
   or successful context destruction under its documented rules. Releasing the observer's
   result cannot retire an in-flight transport reference.
5. The owner stops admission, requests drain or cancellation, observes quiescence, releases
   results and unregisters the wake before disposal. Return busy/pinned with its reason
   while a worker, wake, outstanding packet, loan or borrowed result can still refer to
   storage. Keep library holds through worker exit and the last producer access. No join
   or callback under a lock needed by that worker. Explicitly order signal producer
   unregister, timer abort/wait/drain, message return, device/library close and signal
   free in the task that owns them. Design nonblocking close initiation and a bounded wait
   or observable busy status. Retain L5's abnormal-task limitations.
6. D4's owner takes inbound loans with their session generation/serial and schedules the
   child independently. Reserve child capacity before waiting, release endpoint locks
   and plain workers, and use a finite pump for inbound, async completions and agent
   events. Propagate cancellation by explicit policy down the parent/child relation.
   Return the inbound loan once. A late child result can be consumed for cleanup after the
   parent is terminal. Bound depth and reject cycles or exhausted child credit. A
   nonrecursive one-hop fixture with an unrelated stalled peer and a concurrent healthy
   call is the first gate. Per-peer limits alone cannot protect a healthy peer when
   every worker is blocked. Use fair dispatch and, for the composition profile, explicit
   admission/reserve or a separate bounded executor for the dependency, and document the
   progress guarantee under each profile.

Current ordering needs repair or containment before async publication. In both the
cancelled-setup and normal completion paths, `call_run` sets idle and drops its runner
hold before `plat_done` and before reading the final outcome for return. A concurrent
dispose or next run can therefore see idle while the original runner still touches
storage. Audit concurrent query fields written outside the call semaphore and memory
ordering on SMP. Keep compatibility callers serialized. Add deterministic barriers around
setup, send and post-decision cleanup to prove the new contract. L5 covers normal drain,
provider quarantine and detection of removed tasks, with known gaps for a live Shell
task after command exit, a suspended crashed task and externally removed socket waiters.
A task removal hook may mark/wake without blocking. Release a pin only with return or
specific proof, especially for transitive loans and abandoned TLS arenas.
[Client source](../src/lib/mcplib_call.c) · [Expunge](../src/lib/mcplib.c) · [L5 limits](../AI_context/research/2026-12-05-l5-lifecycle.md)

| Native mechanism | Proposed use and trade-off |
|---|---|
| Vectors plus opaque handles | Submit/cancel, take/query/release and close/drain through direct vectors. No pointer-rich work structures or exposed worker state in the first SDK. Allow optional size/versioned records for stable extensions and use caller-provided buffers or documented retained views. |
| Exec signal plus completion queue | First notification option. One owner-task signal per context or shared application mask by explicit agreement. Consumer allocates/frees a borrowed bit. A library-owned bit must be allocated/freed on its designated owner task. Signals coalesce, so drain to empty and prove arm/check/wait ordering. Publication before wake and producer revocation before bit reuse are essential. |
| Exec completion port | Optional adapter for a native event loop. Use a bounded pre-reserved completion envelope, explicit ownership and return/ack before reuse. A caller-supplied private port survives through unregister/drain; a library-created port has explicit owner and delete rules. This notification path works for HTTP as well as local transports. |
| Callback | Preserve the hub adapter's owner-context callbacks from explicit drain for compatibility. Define borrowed lifetimes and reentrancy. Avoid foreign worker callbacks into unloadable consumer code, including during teardown. |
| Pumpable I/O or external process | A task-affine pump can eventually save worker stacks for simple adapters, but today the blocking shared client and task-local I/O make it a larger rewrite and force consumers to drive deadlines. A daemon can centralize policy at extra startup and failure cost. Test the existing worker design first and revisit with measured need. |

Store a documented wake registration generation and revoke it on normal owner shutdown.
No delivery to stale task/port pointers. A consumer losing its task does not make kernel
I/O, provider loans or accepted operations safe to free. Without safe proof, retain only
bounded, diagnosable state and refuse expunge as appropriate. The current lifecycle
mechanisms rely on task identity and specific AROS behavior. Validate synchronization on
both supported layouts and SMP before claiming cross-task guarantees.

## Message bindings and local transports

Use two internal boundaries. First, form/validate a JSON-RPC message and its MCP metadata
independently of how it is sent. Second, let a binding admit and deliver a bounded
message with an authenticated or explicitly unauthenticated peer context, a connection
incarnation, message identity, deadline, cancellation capability, buffer ownership
and response route. On egress the binding owns framing, I/O readiness, partial writes,
channel loss and any envelope metadata. Preserve the current TLS byte adapter under
HTTP. Do not turn its socket slots and handshake methods into the message API.

On the client, split JSON body construction/response validation from HTTP within
`mcp_client`, and make `mcp_run_call` share schema, protocol exchange and outcome logic
through a binding. Its current `mcp_rx`, probe status, version headers, session IDs,
401/404 handling and per-exchange sockets are HTTP-specific. Stream receivers must
demultiplex notifications and late responses with IDs unique within the appropriate
session/incarnation. On the server, extract the bounded ingress-to-dispatch and
completion-to-response path from `mcp_loop` incrementally, replacing the job's HTTP
request with the minimum protocol context it needs. Keep HTTP parsing, Host/Origin,
Bearer, rate/admission mapping and HTTP/SSE response policy in the binding. Test existing
HTTP framing, version mirroring, auth, schema and responses before and after each move.
Client and server can use different loops as long as both use the shared protocol
and keep their resource contracts. Pin both revisions and the conformance fixture
versions per run.
[Transport overview and custom binding requirements](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports) · [Legacy transport](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)

### stdio, client and server

- The client launches an explicitly selected executable with controlled arguments
  and DOS stream redirection. Prefer a bounded AROS process/pipe adapter over shell
  command strings. The client owns its pipe ends and child supervision, and transfers
  the other ends through documented DOS ownership (`NP_Input/Output/Error` and
  `NP_Close*`). The server uses its own standard streams, driven by an optional
  executable front end over the same dispatch path. One stream pair per child
  incarnation. Clean up partially created pipes, readers and children in reverse order.
- Each line is one UTF-8 JSON-RPC message. Accept fragmented reads and multiple lines,
  bound line size, buffered data and outstanding requests, and serialize writes
  under backpressure. Stdout contains protocol only. Keep stderr separate and drain
  or explicitly route it. Beware of blocking writes as well as reads. Compare
  dedicated I/O tasks for supported pipes with asynchronous DOS packets for handlers
  whose cancellation and buffer return can be proved. AROS `WaitForChar` sends a
  handler action and the reviewed PIPE handler does not implement that action.
  A file handle is therefore insufficient proof of cancellable/readiness-based I/O.
- In 2025-11-25, initialize and send initialized before normal traffic, keep state
  per stream and honor that revision's permitted message directions. In 2026-07-28,
  carry version and capabilities in each request body and use the standard stdio
  probe rules for dual-era peers. Handle recognized modern version errors as modern
  evidence and bound the probe window so an unresponsive legacy peer can fall back
  without confusing a late probe reply with initialize. The modern receiver correlates
  responses and notifications and accounts for subscription IDs where supported.
  Per-request cancellation sends `notifications/cancelled` with the original ID
  and filters late output. Modern servers must stop further messages for the
  cancelled request as specified by the binding. Preserve legacy cancellation
  limitations until qualified against its own spec.
- Close child input for orderly shutdown, supervise EOF/output failure and wait for
  child cleanup. Bound the grace period and report pending cleanup where reliable
  native forced termination is unavailable. Do not infer that RemoveTask is a safe
  substitute for process/packet cleanup. Restart may restore availability using a
  new incarnation and fresh negotiation. Fail outstanding calls once, leaving their
  effect unknown if sent. Subsequent invocations and any subscription restoration
  are explicit and follow the version's contract.
- Process provenance and selected streams supply local context. JSON client
  identity is metadata, not authority. Use explicit tool exposure, controlled
  executable selection and inherited environment/handles. Reject HTTP-only auth
  options at configuration for this binding. Prove a native client and server
  round trip and exercise both directions with independently pinned standard peers.

[Modern stdio](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/stdio) · [Modern cancellation](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns/cancellation) · [Legacy lifecycle](https://modelcontextprotocol.io/specification/2025-11-25/basic/lifecycle)

### Exec Message Ports, client and server

Exec as an MCP transport carries JSON-RPC between two peers on the same AROS system.
An Exec completion port carries library operation notifications to its consumer and
can be used with any transport. Use distinct types, contracts and namespaces.

Start with trusted cooperative native tasks, an explicit retained endpoint reference
and private ports. Prefer versioned, bounded envelopes with owned/loaned payloads
and a private reply port. One reply returns the envelope ownership. The MCP response
and transport-level credit/loan return can differ, particularly for notifications
and cancelled operations. To qualify a modern custom binding, specify bidirectional
delivery including server notifications through a reverse route with its own finite
credit, plus inline metadata, correlation, capability limits, cancellation and
shutdown. A single request/reply message by itself cannot represent that full
contract. Start with a bounded single-call prototype and document the tested subset.
Choose one configured era for the first Exec prototype and define any fallback
explicitly for that binding before widening support.

- The sender owns the allocation, and lends the envelope and buffer from `PutMsg`
  until `ReplyMsg` returns the loan or equivalent proof. The server validates
  envelope version, kind and available length against trusted allocation bounds
  before reading payload, takes bounded receiver credit before enqueue, and
  relinquishes every admitted loan once. A separate reserved control path can
  carry cancel and close during saturation. Scope cancellation to peer incarnation
  and request ID. Reject stale messages after restart, and keep uncertain operation
  effects distinct from credit return.
- Server stop closes admission and withdraws any rendezvous registration before
  draining loans and revoking send rights. The client retains its reply route and
  pending allocations until loans return or quiescence is proved. Timeout or a
  claimant's report that a port is gone cannot free an outstanding loan. `DeleteMsgPort`
  frees its signal but leaves messages unreplied. Abnormal task death can leave a
  pinned or quarantined bounded account with diagnostics. Prevent sends to dead
  task pointers, including after port/identity reuse.
- Public named ports are a possible rendezvous. Upstream `FindPort` documents a
  protected lookup and returns a pointer, with an internal list read lock on SMP.
  Neither guarantees post-lookup lifetime or authenticates the peer. Prove a
  registration/borrow/withdraw protocol on the target SDK before offering named
  discovery. Port names, reply addresses, caller-supplied task IDs and JSON
  metadata convey no privileges. Use explicit endpoint policy and library-held
  references for cooperative callers. Shared address space prevents treating
  arbitrary pointer-bearing messages as a boundary against hostile local code.
- Bound payload, reverse credit, queue, account and outstanding loan counts by
  construction. Raw public `PutMsg` allows pre-admission queue growth and arbitrary
  pointer traffic. Restrict exposure until mediated admission can enforce the
  intended guarantees. Compare local Exec and HTTP loopback with the same tool,
  payload and concurrency. Test both native Exec roles with AROSTCP absent and
  observe that no bsdsocket, DNS-SD or TLS library is opened.

A stdio-to-Exec helper is a later option for a CLI that must reach an existing native
endpoint. It must preserve backpressure and correlation across both legs and must
not elevate trust from claimed stdio identity. One-shot Exec messages are smaller
than per-client sessions, while retained peer references and credits make lifetime
and notifications tractable. Compare the helper against direct stdio and loopback
HTTP after the local contracts are proven.

Native code reviewed at AROS `cf305037adbc34dbe47cc1777f2a560eda58232d` includes
`rom/exec/{findport,putmsg,replymsg,deletemsgport,allocsignal,freesignal}.c`,
`rom/dos/{createnewproc,waitforchar}.c` and `workbench/fs/pipe/pipe-handler.c`.
[AROS source](https://github.com/aros-development-team/AROS/tree/cf305037adbc34dbe47cc1777f2a560eda58232d)

## Security, recovery and the independent findings

Keep the application responsible for where credentials come from, storage, pairing,
which tools are exposed and whether to re-enable a peer. The library owns bounded
validation and copies, binding-scoped authority, redacted diagnostics and clearing
its copies. HTTP/TLS owns verified name/trust, per-request Bearer, Host/Origin and a
typed classification of refusal versus transport failure. Include temporary wire
copies (`mcp_client` builds an Authorization line in the request buffer), parsed
server header storage, async queued data, TLS state and partial-create/failed-refresh
paths in the credential audit. Wipe at last safe access even on error. Retain
credentials for a single configured authority, never copy them into completion,
catalog or discovery data. Avoid forwarding them after peer or authority change.
Abnormal owners and quarantined buffers can delay safe wiping. Tests must use
sentinels and never print real credentials.

ISSUE-0029 already covers the earlier `410340a` findings. The corrective work
makes engine/native authentication and the current TLS refusal paths terminal with
diagnostics, makes unattended refusal exit with 10, updates the port/catalog and
clears the engine REST Bearer body copy. Keep known certificate/name/configuration
failures and HTTP 401 stopped until reconfiguration. Report transient I/O separately
where the binding can prove it, and allow bounded backoff for connection/list
maintenance with jitter and a per-peer budget. Existing hub policy stops on
`MCPR_TLS` broadly. Do not retry a TLS verification failure or loosen verification to
improve availability. Reconnection is distinct from invocation replay. Keep engine
pairing and engine/WSS reconnect behavior outside the library. Test invalid and
overlong credentials separately from a well-formed wrong token and a wrong CA.
Evaluate enforcement of off-loopback HTTP policy at endpoint creation/start via
explicit transport security options, after compatibility tests for current users.
Keep the explicit lab exception and prevent insecure automatic fallback.
[ADR 015](adr-015.md) · [ISSUE-0029](../AI_context/issues/ISSUE-0029.md) · [TLS follow-ups](../AI_context/issues/ISSUE-0020.md)

The follow-up findings from Ash at `f5a7252` have their own
[source investigation](../AI_context/research/2026-12-08-ash-validation-f5a7252.md)
and independent correction candidates. The first exercise should cover invalid
probe results under multiple compilers. The second should account for native
signals per owning task, including dependency-owned signals and Shell return.
Neither depends on the new client or local bindings.

The existing hub distinguishes unavailable, backoff and stopped peers. Preserve
that distinction when routing newly submitted work. An unavailable peer should
refuse admission with a reason or use a separately bounded, deadline-charged
queue if a consumer opts in. A failed refresh cannot silently bind an existing
operation to a changed authority or catalog generation. Catalog refresh and
cancel control need a reserved path so delayed consumers cannot block cleanup.

## Implementation sequence and review gates

| Increment | Work and acceptance |
|---|---|
| Independent corrective work | Qualify and fix the probe warning. Reproduce and assign the signal leak before choosing a coordinated port/dependency repair. Test each independently. Track the separate timer initialization unwind found in the example. |
| A. HTTP contract and baseline | Record the common message and ownership sketch using HTTP, stdio and Exec as design inputs. Re-run L1–L6 baselines at the reviewed revision. Add deterministic gates for call return vs. dispose, next run, query and expunge. Fix the run ownership boundary while retaining existing blocking call behavior. |
| B. Native async for one configured peer | Reuse the hub scheduler/worker and cancellation experience over the current HTTP runner. Introduce provisional vectors and an owner wake plus drain, a retained bounded result, and observable quiescence/close. Prove an existing deferred provider and outbound client compose on one native owner. This is the D4 gate. |
| C. Managed peers | Integrate catalog, refresh, isolation and reconnect policy over the same operations. Keep the compatibility wrapper until host hub and OpenCode attachment parity are demonstrated. Compare lazy components and packaging. Qualify multiple independent contexts and resource accounting across contexts. |
| D. Transport consolidation and expansion | Prioritize Streamable HTTP SSE and stdio. Qualify native Exec, a bidirectional stdio/Exec adapter, and the custom WS/WSS binding in both roles. Retain the HTTP and A–C regressions. See the stage D qualification plan below. |
| E. SDK and ABI review | Start only after the stage D and consolidated technical review. Stabilize the ABI and consolidate the public headers, vectors, SDK and native AROS-style AutoDocs against the implemented contracts. Select packaging using native measurements. Publish a header with supported SDK/layout matrix, version plus feature negotiation, register assignments, ownership and deprecation rules. Append vectors or introduce a documented incompatible version when semantics/layout require it. Keep private APIs version-pinned until then. |

ISSUE-0030 owns A–C and public interface review. ISSUE-0019 owns transport
qualification, including the existing SSE work tracked by ISSUE-0005,
ISSUE-0011 and ISSUE-0022. The maintainer accepted stage C at `931204e` within
its demonstrated scope. [Stage C evidence](../AI_context/research/2026-12-08-managed-client-c.md)

### Stage D bindings and qualification

1. **Streamable HTTP SSE.** Keep modern streams request-scoped, support JSON
   and SSE in the client, and exercise response streaming, allowed related
   notifications, subscription streams and disconnect cancellation. For the
   2025-11-25 era exercise explicit cancellation, session scoping, optional GET
   streams, permitted server requests, and cursor-based reconnect within the
   original deadline. MRTR continuation has an independent effect contract. The
   2024 HTTP+SSE transport requires a demonstrated compatibility need.
   [Modern Streamable HTTP](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/streamable-http) ·
   [Legacy Streamable HTTP](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)
2. **stdio.** Share JSON-RPC encoding, classification and provider dispatch
   across transports. Exercise a native client that owns the child's process and
   DOS handles, and a native server on inherited handles. The pipe handler's
   lack of `ACTION_WAIT_CHAR` makes read interruption and handle ownership
   acceptance tests for any packet or independent reader design. Validate UTF-8
   newline framing, stdout reserved for messages, stderr diagnostics, peer EOF,
   deadlines and per-request cancellation in both supported eras.
   [Modern stdio](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/stdio)
3. **Exec and stdio interoperability.** Use a cooperative local endpoint with
   bounded admission, a pinned endpoint reference, and explicit message return
   before reclamation. Keep transport ports distinct from async completion ports.
   Use direct access when both peers support the same binding. For mixed
   bindings, provide optional stdio/Exec adaptation using the native
   mcp.library execution and transport interfaces, hosted by the consumer or
   endpoint where practical. A conventional client may launch a short-lived
   stdio entry point to attach to an Exec endpoint when it requires subprocess
   stdio. An Exec consumer can start or attach to a stdio child directly
   through the library's client binding. Neither path requires a resident
   gateway or the OpenCode adapter.

   Initially bind one stdio connection to one admitted Exec attachment when
   forwarding between endpoints. Place the child or borrowed stream,
   bounded buffers and outstanding request table under the route's ownership
   contract. Shared child multiplexing would require independent identity,
   version and cancellation evidence. Correlate per route and direction,
   preserving string and integer JSON-RPC IDs and the native operation
   identity. Forward negotiated capabilities within an era supported by both
   legs. Bind authority to the configured endpoint and locally verified
   ingress context. Reserve forwarding capacity for cancellation and teardown.
   Exercise direct stdio and Exec independently, then both adaptation
   directions without TCP/IP, including permitted reverse requests and
   notifications, cancel versus completion, saturation, peer exit and late
   replies. Retain mappings and messages until both legs quiesce. Measure
   adapter resources only for routes that enable adaptation.
4. **Native WS/WSS.** Qualify RFC 6455 upgrade, framing, fragmentation, control
   frames, close and TLS for client and server. Document endpoint selection,
   negotiated binding identifier, one MCP JSON-RPC message per text message,
   version negotiation, cancellation, authority, authentication and limits.
   Establish interoperability with a separately implemented peer speaking the
   same custom binding. Assess the generic WebSocket prototypes in
   `aros-websockets`; the experimental OpenCode event/control endpoint is a
   separate application contract with its own authentication and lifecycle.
   Confirm code provenance, entropy availability and dependencies before
   importing pieces or introducing a native library dependency.
   [RFC 6455](https://www.rfc-editor.org/rfc/rfc6455)

Preserve the stage B artifact and existing mcp.library behavior. At the stage D
review report official fixtures by era and role, independent peer checks,
native hosted and m68k evidence, and any limitations in the following ledger.

| Qualification area | Baseline and follow-up |
|---|---|
| SMP and lifecycle | Existing native runs exercised single execution environments. Repeat concurrent shutdown, cancellation, transport loss and expunge races on SMP. |
| TLS | Native async and managed TLS remain open. Qualify TLS and WSS on the transport side and verify ownership and cancellation under concurrent runs. |
| Resources and stack | C measured exercised plaintext paths. Measure stack high-water including TLS, nested calls and bridge paths, plus signals, ports, buffers, task counts and quiescence. |
| Memory, latency and scale | Compare simple HTTP, local bindings, bridge and managed workloads under pressure. Account for worker reservations, idle cost and saturation. Retain the baseline m68k AvailMem failure in comparisons. |
| Modularization | Measure image and runtime costs of selecting each binding, including TLS and network dependencies. Decide packaging from measurements before ABI stabilization. |
| Independent builds | Repeat with Clang and an independent SDK. Preserve the outstanding Ash checks in their original issues. |

### Temporary consumer-first review checkpoint

Pause transport expansion at `b8e30b7`. The maintainer asked to examine actual
consumer needs before further implementation. The [consumer integration review](consumer-integration-review.md)
proposes D4 first and OpenCode in parallel on the current experimental baseline.
The D scope and review gate below remain intact. The consumer findings may
reprioritize parts of D after review. Keep ISSUE-0016 in view for Exec and
public interface impacts without assuming a dependency on application.library.

### Original sequence after stage D

The timing of consumer review below records the original sequence. The
temporary checkpoint moves that assessment forward; the consolidated review
and E remain downstream.

1. Complete and qualify D, then submit its evidence and limitation ledger for
   review. Keep the experimental interfaces available to consumers. The D
   delivery is the input to the later technical review.
2. After D review, evaluate the same pinned experimental build with two
   independent consumer tracks. Each track can start when its required
   binding and fixture are available, without waiting for the other. Pin the
   library commit, headers and vectors, and share the same resource and
   lifecycle reporting format. The post-D exercise leaves the separately
   authorized D4 review against the B reference available.
   - **OpenCode.** Exercise transport selection, discovery and catalogs,
     authentication and pairing, concurrent peers, reconnect and teardown
     against the pinned integration. Identify direct native MCP paths and
     OpenCode event/control behavior that still needs translation. Compare
     retaining, narrowing or replacing the existing adapter by interoperability,
     failure behavior and measured resource costs. Keep the pinned integration
     working until an alternative is qualified.
   - **agents.library and aros-agents D4.** Use the accepted B reference for
     comparison and review D4 in aros-agents. Demonstrate inbound provider
     work composing with asynchronous outbound MCP on the same owner, without
     consumer-managed workers or transport polling. Qualify terminal result
     ownership and quiescence, competing operations under saturation, cancel
     and deadlines across the inbound/outbound boundary, and safe owner shutdown.
     Exercise more than one binding where applicable and document how managed
     peers fit the D4 use cases. Decisions and changes in aros-agents remain
     under that repository's review.
     [D4 outbound handoff](https://github.com/JJDSNT/aros-agents/blob/ec9474e43fe3425f80c47245487519032abe5d78/docs/d4-mcp-outbound-handoff.md)
3. Consolidate both consumer reports and the D ledger before selecting pre-ABI
   changes. Each report records its library build, consumer revision,
   configurations and limitations. Compare shared behavior across the use
   cases and attribute consumer-specific constraints to the owning layer.
   Include SMP, TLS, stack, memory, execution limits, modularization, independent
   toolchains and platform-specific evidence. Collect baseline measurements
   during D so the review can compare actual paths.
4. Agree on the pre-ABI interventions from those findings. Execute and qualify
   changes affecting compatibility, lifecycle, supported configurations or
   documented guarantees. Record the disposition of deferred items. For an
   affected contract, rerun both consumer checks where applicable on the
   candidate interface, alongside the verified transport and lifecycle suites.
   Record any outstanding evidence explicitly before making an ABI commitment.
5. Start E after these reviews and interventions. Publish a consistent ABI,
   SDK, headers, vectors and AROS AutoDocs for the resulting support matrix.

D remains the implementation scope. Consumer evaluations and any work they
motivate are separate follow-ups. Keeping the OpenCode adapter is a valid
outcome when the engine contract still needs it.

### Stage E publication

After the preceding reviews and pre-ABI interventions, establish the supported ABI
matrix and publish consistent headers, vectors and SDK artifacts. Write one
native AutoDoc per public entry point with calling convention, ownership,
lifetime, permitted contexts, outcomes and related entries. Use the structured
sections in AROS `rom/exec/putmsg.c` and the AROSTCP bsdsocket AutoDocs as
references. Compare source extraction (including the AROS tree's
`tools/dtdesc/c_iff/autodoc.pl`) and the Developer/Autodocs artifact layout used
by OpenURL before selecting a reproducible generation and packaging path.
Cross-check the published inventory against the SDK and vector table.

### Execution through the stage B review

The maintainer authorized both Ash follow-ups within the same work period as A and B.
They have independent source changes and acceptance evidence. Stage C waits for review
of B and the reported status of both follow-ups.

- ISSUE-0032 is a shared HTTP client correction. Run its bad-response fixtures with
  the A HTTP regression and repeat the compiler warning gate with Ash's Clang/SDK.
  Keep the fix independent of the async vectors and preserve era-selection behavior.
- ISSUE-0033 has two separable paths. First verify the application unwinds a failed
  timer `OpenDevice` after allocating its request. Separately trace the normal
  SECONDS exit with PAIR and TOKENFILE-only reuse in the pinned port build. Verify
  command-task curl/TLS teardown on successful and failed PAIR. Record actual
  signal ownership and the before/after Shell mask. The exact Ash warning remains
  unassigned without the original inputs or a matching trace.
- A and B can use the existing native harness and share HTTP regression runs.
  The OpenCode port build, engine and independent SDK can be prepared or qualified
  separately. Report any missing build inputs or unavailable external validation
  at the B review, keeping the issue open with the remaining acceptance work.

### Acceptance and regression oracle

The source baseline `63b2f13` passed the existing `rtk make test` host suite and
`rtk make test-hub` during this investigation. The hub passed 65 checks under
ASan/UBSan and 65 under TSAN, with zero failures. The proposed native runs,
performance comparisons and SDK
qualification remain implementation acceptance work.

- For each accepted operation, count one terminal result even with delayed drain,
  concurrent cancel, duplicate cancel, timeout, disconnect and late reply. For
  refused operations count zero requested sends and zero completion records.
  Capture remote invocation counts using a fixture. Exercise the queued, setup,
  pre-send, partial-send, post-send and teardown boundaries. Verify immutable
  retained results, full result credits, stale generation rejection, destructor
  ordering and exactly-once provider and port loan return.
- Inject each startup failure (allocation, signal, port, timer request, open device,
  child/worker creation and transport setup), then reopen successfully. Check
  normal close and expunge with outstanding results, loans and workers, and
  abnormal removal/suspension in disposable benches. Verify task/signal/port/handle
  counts and explain each unavoidable pin. Exercise live Shell return and repeated
  cycles separately from removed tasks. Where a pin remains, verify resource bounds,
  reason reporting and silence toward dead wake targets.
- Run `make test`, `make test-hub`, the era, TLS/auth and OpenCode suites where
  dependencies are present, and the native L1–L6 scripts including `life2.script`,
  provider C/D/A, DNS-SD with and without SDK support, ARDA and O8(b)/O9/O10.
  Exercise valid and invalid credentials, wrong CA/name, temporary outage, retry
  exhaustion and no cross-peer secret use. Run host ASan/UBSan and TSAN for applicable
  targets, plus malformed and oversized frame fixtures. Keep official conformance
  runs separate from regression parity and archive failures by requirement.
- stdio tests include fragmented UTF-8 lines, invalid and oversized lines, stderr
  pressure, partial writes, withheld reads, EOF mid-message, emitted cancellation,
  late replies, startup failure and reopen. Assert zero non-protocol output on
  stdout. Exec tests include invalid envelope, credit exhaustion, revoke while
  in flight, cancellation with return still pending, forged identity and stale
  endpoint generation. Require equal tool results, schema refusals and outcome
  classifications where the tested bindings share semantics.

### Cost and native qualification

Run matching `-O2` hosted x86_64 and emulated m68k baselines and candidates against
the same pinned images, with compiler, SDK, flags, target, binary hash, enabled
features and fixtures recorded. Retain L6's linked versus shared 4 × 50-call
control with `callbench` and native scripts, then sample enough calls to report
median and p95, failures and range across repeats. Measure cold initialization
separately from warm per-call cost, queue wait, wire and handshake time, completion
wake delay, cancellation-to-terminal and terminal-to-quiescence. Compare plain and
TLS (on capable targets), loopback and local bindings, one peer and saturation, and
several coexisting consumers. Real m68k hardware and TLS with entropy need separate
evidence under ISSUE-0008 and ISSUE-0020.

Report text/data/bss, resident load and relocations, heap high-water, bytes per
endpoint/context/peer/operation, retained request/result/catalog bytes, task count,
signal/port/IO allocations and total reserved stacks. Measure stack watermark from
native entry through initialization, parsing, validation, TLS and stop/error paths
on caller, coordinator, worker and provider tasks. The current hub asks for 64 KiB
per worker. Select stack limits only after worst-case probes on both targets and
explicit margin. Repeat at least 20 setup/drain/unload cycles after warmup, with
before/after availability and exact resource counters. Report first-use stack,
network and DOS growth separately from cumulative live allocations. Require zero
extra executor tasks, stacks, ports or signals for a sync-only client and zero
outbound allocations for an endpoint-only profile. Require zero TCP/IP opens for
local-only profiles. Review any measured code-size or latency regression against
the same-revision baseline before packaging selection. Set numerical latency and
stack budgets from those measurements before a release claim.

Build with project GCC SDKs and an independent Clang x86_64 SDK. Record task-spinlock
and task-nospinlock, explicit-base convention, AROS kernel/image, mbedTLS/runtime
build, and optional DNS-SD packaging. Check vector calls and loader relocation on
each supported SDK, including r12 where its convention requires it, both build IDs
and no unintended CRT or pthread dependencies for the native library. Treat the
existing r12 heuristic as advisory until checked against disassembly and a
native explicit-base caller. Repeat Ash's QEMU lane and request an independent
run of lifecycle/composition and guarded credential regressions with OpenCode
v2.4.5. Reuse the Dell lane from the earlier report when available and record
actual SMP concurrency coverage separately. Compare vector argument widths,
alignment and 64-bit identity out-parameters on m68k. A successful build alone
does not qualify a runtime or an SDK combination.
[Test benches](test-benches.md) · [SDK evidence](../AI_context/research/2026-12-06-sdk-builds.md) · [L6 baseline](../AI_context/research/2026-12-05-l6-cost.md)

### D4 handoff criteria

After approval and completion of B, hand aros-agents a pinned experimental
artifact, header, source revision, SDK fingerprints and the native composition
trace. Require three fixture scenarios on hosted x86_64 using the same supported profile:
outbound, inbound deferred, and inbound triggering one outbound call under the
same owner. Include concurrent inbound/healthy-peer progress under an unrelated
stall, bounded refusal, pre-send and post-send cancel, late result drain, separate
effect and quiescence, and safe close/expunge. Demonstrate an explicit configured
HTTP peer on loopback, optional library opening, and no consumer-owned MCP worker.
D4 retains its own policy, selective exposure and agent execution acceptance.
Managed catalog, stdio, Exec transport, public ABI freeze, OAuth, SSE completion
and advanced discovery are outside this gate. aros-agents reviews its revised D4
design against that artifact before implementation.
