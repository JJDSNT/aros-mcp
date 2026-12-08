# HTTP call lifetime and native async client, stages A and B

2026-12-08 · Accepted by the maintainer at `108b600` within the demonstrated scope. Stage C authorized.
[Approved plan](../../docs/client-execution-and-transports.md) ·
[Experimental integration reference](../../docs/experimental-async-client.md)

## Stage A

A call keeps its runner and active hold through setup, network/TLS use and cleanup.
The terminal decision is serialized with cancellation. The cleanup state prevents a
second run, disposal and borrowed answer delivery after the decision and before
task-owned native resources are closed. The blocking call returns its own outcome
snapshot. Era and response diagnostics are published under the call semaphore
instead of being mutated while other tasks query them. In the abnormal abandoned
TLS case a call with an arena still registered cannot be reused. Synchronous callers
must still keep their library and storage live through all participating vector
invocations.

Build the fixture with `AROS_CFLAGS=-DMCP_TEST_CALL_LIFETIME`, then run
`tests/aros/call.script` with the build's `lib/` directory. The test gate is absent
from the normal build. It stops on setup and before teardown. The owner cancels
one run in setup and also checks a successful run. Both retain their turn and
global active hold, refuse rerun/dispose and withhold the result until cleanup.
Those deterministic checks passed on hosted and emulated m68k. All hosted
checks passed. In m68k, the unchanged L4 AvailMem plateau check failed
in both A runs and in the unmodified `b4aac60` control. All three
recorded the same sequence for the five rounds of ten calls, in bytes:
`-16648, 0, -135168, -16648, 0`. The previous TCP-only controls recorded
the same step sizes. Keep the plateau check as written. This comparison
identifies a baseline failure on this bench and provides no evidence of an
additional allocation introduced by A.
[Previous baseline](2026-12-05-l4-client.md) ·
[A repeat](logs/2026-12-08-async/a-m68k-repeat.log) ·
[Unmodified control](logs/2026-12-08-async/a-m68k-baseline.log)

The transport boundary remains internal. HTTP still owns framing, TLS and wire
progress. The runner gets an optional first-write admission hook for async
calls. The cancellation/first-write decision is under one semaphore. Before an
attempted invocation write it proves no invocation. After permission, effect is
conservatively unknown on cancel. HTTP probe and schema lookups keep their existing
paths. The async deadline charges queue and setup time on the same monotonic clock.

## Stage B

The experimental candidate `mcp.library 0.7` uses one execution worker and one
accepted/retained operation per configured peer context. It reuses the same
HTTP runner as synchronous execution. Its one-credit state machine follows the
hub's bounded ownership and cancellation contracts. Catalog scheduling, multi-peer
management and existing bridge migration remain stage C. Opening the library and
using sync/endpoint vectors keeps runtime async allocation at zero. The async text
remains in the image. No physical split was selected.

`tests/aros/async.script` starts linked peer programs that hold no `mcp.library`.
`asynctest` opens the experimental library and uses its existing deferred provider
session. Its owner handles a parent loan plus a separate inbound request while
the parent waits on an outbound child. The child and independent operation
complete while another HTTP server has one outstanding sleeping invocation.
The stalled peer's server counted one execution on each lane.
[Hosted peer](logs/2026-12-08-async/b-hosted-stalled-peer.log) ·
[m68k peer](logs/2026-12-08-async/b-m68k-stalled-peer.log)

The fixture drives both HTTP legs through the async client and responds through
the deferred provider interface. The logs also cover
wake, stale cancellation/release, one-time retrieval, retention/backpressure,
a short deadline, pre-send and post-send cancellation, a late provider loan
return, close with a retained result, and deferred expunge. The fixture uses no
consumer-owned outbound runner.

Build with `tools/build-aros.sh` using each target's SDK, copy the linked
`OUT/mcpserver` to `OUT/lib/mcpserver-linked`, and boot the result with
`tests/aros/run_hosted.py` or `tests/aros/run_amiga.py`, the image environment
described in [test benches](../../docs/test-benches.md), and
`tests/aros/async.script OUT/lib`. The kernel, Exec/DOS and SDK source revision
is `cf305037adbc34dbe47cc1777f2a560eda58232d` in both lanes. The hosted compiler
is x86_64-aros GCC 10.5.0 (task-nospinlock, base-last). The m68k compiler is
m68k-aros GCC 6.5.0 (task-nospinlock, base-regs) with a 68030 Amiberry profile.
Both candidate runs passed 69 checks. The fixture's `MCPQ_ASYNC` count and
owner signal mask return to baseline in 20 idle open/close cycles before library expunge. See the raw per-lane logs below.
The original expunge trial used library-backed peer executables.
Their live opens made the expunge oracle fail. Re-running with genuinely linked
servers removed that confounder.

| Observation | Hosted x86_64 | Emulated m68k |
|---|---:|---:|
| Two idle contexts with 2 KiB request, 8 KiB answer/list and 256 nodes per parser, whole-system AvailMem delta | 212,016 B | 204,328 B |
| Twenty idle context cycles, whole-system AvailMem difference | 0 B | 0 B |
| One composed round trip with a separate stalled peer | 70 ms | 641 ms |
| Twenty steady loopback discover calls, sync p50 / p95 | 0 / 5 ms | 72 / 81 ms |
| Same calls through owner wake and async take/release, p50 / p95 | 0 / 5 ms | 83 / 89 ms |
| Stage A → B library GNU `size` text | 113,672 → 120,688 B | 90,900 → 95,940 B |
| Async worker stack reservation | 65,536 B | 65,536 B |
| GCC `-fstack-usage` worker / run / protocol / wire individual frame estimates | 128 / 576 / 464 / 1,184 B | 112 / 388 / 340 / 1,136 B |

These sampled figures are for local plaintext read-only work. The guest clock
quantizes short intervals, and hardware/cache/guest load can change the samples.
They are neither capacity estimates nor a basis for lowering stack reservations.
Frame reports exclude deeper callees, kernel, native vector, TLS and exceptional
paths. High-water measurement through native startup and teardown, independent
Clang/SDK and live SMP acceptance remain open. This candidate explicitly declines
multi-CPU async creation because Exec Forbid is CPU-local there. Forced removal
of a running task may pin memory and library references under ADR 006. Native
recovery and startup failure injection have not exhausted every path. Hosted
OpenCode pairing/auth validation uses the existing bridge's synchronous calls.
It does not qualify async TLS.

Host `make test test-era test-hub` passed. The probe fixtures include a
plain 4xx and a mismatched JSON-RPC response ID. The hub passed its existing
65 checks per sanitizer build. Hosted [L5 lifecycle regression](logs/2026-12-08-async/l5-hosted.log)
passed, including provider quarantine and expunge/reload. Native stage B logs are archived independently
of the profile changes for later work. The transport-independent message API,
durable async results for other bindings, managed catalog and public ABI are
later work.

Native review logs: [A hosted](logs/2026-12-08-async/a-hosted.log),
[A m68k](logs/2026-12-08-async/a-m68k.log),
[B hosted](logs/2026-12-08-async/b-hosted.log),
[B m68k](logs/2026-12-08-async/b-m68k.log).
[Ash follow-up](2026-12-08-ash-validation-f5a7252.md)

## Candidate artifacts

The native outputs are in `build/stage-b-candidate-hosted/lib/` and
`build/stage-b-candidate-m68k/lib/` in the review workspace. These are the
artifacts used for the archived B logs. The source and build recipe are
the portable handoff. The two library ELFs have no undefined symbols.
A compile-only AROS wrapper passed `McpLibBase` as a local parameter to
`McpAsyncSubmit` with both SDKs. Neither object has an undefined base or
runtime symbol. The exact input and policy surface is specified in the
[experimental client reference](../../docs/experimental-async-client.md).

| File | Hosted x86_64 SHA-256 | m68k SHA-256 |
|---|---|---|
| `mcp.library` | `ebfc894096f121b2fa0d8a864c228485b5f399d3fa65dca9e0eb05a24466383e` | `fb7aba727f26312bef18f3dd3153b180f1d2920a1a88703f7db72dfec3e39409` |
| `asynctest` | `5825d771004c483b9104bd586ad946291ff40fb1348c7d46feb5a8563147cadf` | `a380ae0701a779dd1fabe3253eb4641b4b9d435b5fe7bc790bcad2336b720ebd` |
