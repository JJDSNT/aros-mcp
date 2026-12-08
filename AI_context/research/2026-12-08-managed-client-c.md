# Stage C managed HTTP client

The maintainer accepted this delivery at `931204e` within the scope of the
evidence below and authorized stage D. Outstanding qualification remains open.

2026-12-08 · Candidate for maintainer review · [ISSUE-0030](../issues/ISSUE-0030.md) ·
[Approved sequence](../../docs/client-execution-and-transports.md)

The native group uses the existing `mcp_hub` scheduling, catalog, backoff,
credential and cancellation code. The new library coordinator owns service
progress and uses native timer waits without a socket base. Its workers use
the same deadline-aware HTTP call execution as stage B. Each bounded peer lane
retains its call configuration and negotiated state. A group wake announces
copied snapshots and retained terminal results. Result bytes are reserved at
admission so delayed consumers cannot tie up a worker lane or drop accepted
results. An expired queued call wakes and completes through the coordinator
even when all workers are occupied. The fixture initially exposed a missing
coordinator wake on submission. The final code explicitly kicks the coordinator
and derives its timer from the earliest pending deadline.

The optional native managed profile uses up to eight peers and two to four
workers per group, with a two-group library limit. One peer cannot occupy
the whole pool. The integration avoids duplicating the old policies, or
creating one worker per peer. Legacy adapter users keep their existing caller
contract. The catalog parser's scratch array is allocated on first use and freed
when the last peer is removed or the group shuts down.

[Managed API](../../docs/experimental-managed-client.md) ·
[Stage B pin and acceptance](2026-12-08-http-async-a-b.md)

## Reproduce

Use `tools/build-aros.sh` and the same native images and toolchains as stage B
(`cf305037ad` SDK source, x86_64 GCC 10.5.0 base-last, m68k GCC 6.5.0 base-regs).
Stage `OUT/lib/{mcp.library,hubtest}` and the linked `OUT/mcpserver` as
`mcpserver-linked`. The fixture runs with `tests/aros/hub.script` in the
hosted or Amiberry runner. Stage the original stage B `asynctest` as
`b-pin-test` for binary compatibility. For instrumented stack samples, build
with `AROS_CFLAGS=-DMCP_TEST_HUB_STACK` and stage those outputs as
`mcp-probe.library` and `hub-probe`. Both binaries in a probed pair must use
that flag. The script checks each profile in sequence and records each native
return code. [Bench setup](../../docs/test-benches.md)

`make test` passed on the host. The existing hub regression passed 65 checks
per ASan/UBSan and TSAN configuration. `make -C examples/opencode4aros
check-multi OPENCODE=...` passed 24 checks per sanitizer configuration with
the pinned v2.4.5 engine and the compatibility adapter. The host suite needed
local socket access outside the restricted sandbox. An initial changed
scratch accounting check caught the missing decrement after stop. Allocation
and byte accounting now unwind on both removal and shutdown.

## Scope retained for review

The native managed fixture exercises port-based HTTP peers with separately
configured authority and modern protocol. It covers catalog generations,
automatic relisting and recovery when an explicitly configured peer comes online,
401 terminal stop, result credit and short output buffers, progress past one
stalled peer, queue expiry with both workers occupied, cancellation and close,
stale identities, and expunge. Its peer applications are linked executables
without `mcp.library` opens. The instrumented run paints a safe portion of
each native stack and samples overwritten bytes for the exercised plaintext
paths. The instrumented numbers include an unpainted frame margin and leave
startup and teardown outside the measurement boundaries. They do not justify
lowering stack reservations for arbitrary workloads.

This candidate keeps the single-CPU condition and task-removal limits of B.
Managed TLS through the new surface, SMP and the independent Clang/SDK remain
unqualified. The stage B baseline m68k memory test limitation and the pending
independent ISSUE-0032/0033 checks remain as recorded. Packaging is still
experimental. The larger shared library image matters on m68k, even though
a simple synchronous consumer and an existing B client allocate no managed
workers, queues, catalog scratch or result storage. The managed API is
separate from the B pin. Native OpenCode migration to that API has its own
qualification work. Stage D awaits review.

## Native evidence and proportionality

| Measurement or check | Hosted x86_64 | Emulated m68k |
|---|---:|---:|
| Managed fixture | 45 passed | 45 passed |
| Instrumented fixture | 46 passed | 46 passed |
| Original Stage B binary on the uninstrumented C library | 69 passed | 69 passed |
| Empty group, whole-guest AvailMem reduction | 200,928 B | 175,816 B |
| Four configured peers, whole-guest AvailMem reduction | 532,880 B | 442,864 B |
| Four peers, owned hub/directory/catalog bytes, excluding lane blocks | 66,083 B | 63,997 B |
| Worker / coordinator sampled depth | 5,488 / 4,408 B | 4,096 / 1,272 B |
| Twenty warm idle group cycles, whole-guest AvailMem delta | 0 B | 24 B increase in memory used |

The coordinator returned the 750 ms queued operation as timeout/effect none
while the other two requests were cancellable. The result did not consume a
worker. The first call/release observation on m68k used 66,080 more bytes of
whole-guest memory, while the instrumented repetition in the same boot
showed zero. This transient whole-system measurement cannot attribute memory
to the hub. The group count, owner signal mask and expunge checks passed on
both systems. Native C qualification used one emulator per architecture in
the final run after earlier concurrent m68k boots hit the startup progress
watchdog.

[Hosted test](logs/2026-12-08-managed/hosted.log) ·
[Hosted stack](logs/2026-12-08-managed/hosted-stack.log) ·
[Hosted B pin](logs/2026-12-08-managed/hosted-b-pin.log) ·
[m68k test](logs/2026-12-08-managed/m68k.log) ·
[m68k stack](logs/2026-12-08-managed/m68k-stack.log) ·
[m68k B pin](logs/2026-12-08-managed/m68k-b-pin.log)

## Candidate artifacts

The tested inputs are in `build/stage-c-combined-hosted/` and
`build/stage-c-combined-m68k/`. The normal `mcp.library` outputs have no
undefined symbols. The `b-pin-test` inputs are byte-identical to the accepted
B artifacts. Their SHA-256 values match the Stage B evidence.

| Normal library | SHA-256 | Image text B → C |
|---|---|---:|
| Hosted x86_64 | `a34b46e775d0a79f81eb171dbe6ed9152c1e82d1e710c144fec01f7d861a6c1b` | 120,688 → 142,432 B |
| Emulated m68k | `5ddddcdac927088f5ba43c277269b96748de1752ad2415d697fdff10f365fe90` | 95,940 → 112,612 B |

The four-peer profile has two 64 KiB workers and one 24 KiB coordinator.
Its 152 KiB stack reservation is 104 KiB below four independent 64 KiB
worker reservations. The comparison covers stacks only. At two peers the
coordinator adds 24 KiB over two independent worker reservations, and for
one peer the existing stage B path is smaller when catalog management is
unneeded. Native call/result buffers and operating-system allocations
still contribute to total memory. The coordinator stores one directory
and one catalog scratch area per group. Queued result credit survives
peer removal. The fixture's 16 KiB result budget permits two accepted
calls of 8 KiB each.
