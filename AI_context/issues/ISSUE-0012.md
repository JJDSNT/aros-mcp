---
id: ISSUE-0012
title: "Shared mcp.library and expunge"
status: done
priority: critical
type: feature
owner: jaime
milestone: M2
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0015, ISSUE-0017]
---

# Why

M2 asks for expunge safety; today the code is linked into each program. ADR 009 asked for
prototype evidence first, which now exists.

# What blocks it

Nothing technical. Asked again in full on 2026-11-30:

| Candidate | Blocks development? | Blocks safe or reliable use? |
|---|---|---|
| ADR 011 trial | did; done, see ISSUE-0017 | - |
| ISSUE-0016, registration and activation | no: the library works with explicit handles | comfort only |
| ISSUE-0013, TLS | no: plain HTTP on loopback is enough to build and test | **yes**, for anything off a trusted bench |
| aros-matter 0011, entropy | no | **yes** for TLS keys; and only there |
| aros-matter 0012, TCP keys | no | hardening; no direct use by MCP |
| aros-matter 0013, TIME_WAIT | no; about 0.5% of rapid loopback reconnections wait, tests must tell that from a defect | reliability of short connections |
| ISSUE-0005, SSE | no; no claim of conformance | conformance |
| real hardware (ISSUE-0008) | no | claims about small machines |

# What

Internal, unstable library over the same core. No public header, no stable vector, no version
promise. Models A, C and D as they are.

## Steps, each with its test first

| Step | Content | Evidence |
|---|---|---|
| L1 | shell: resident, open, close, expunge; private vectors | open/close balance, expunge refused when open, done when not; hosted, m68k emulated |
| L2 | endpoint: create from a profile, add plain tools, start, stop, dispose; opaque handle | what mcpserver does today, through the library; two endpoints of two programs; memory balance |
| L3 | provider sessions by vectors, instead of `mod_api` | `trial.py` C, D, A unchanged in its answers |
| L4 | client: one call, bounded, cancellable from another task | what mcpcall does today; cancel races as in M0b |
| L5 | expunge with everything: active client, server, session, quarantine that never returns | refused, reason visible; never a use after unload |
| L6 | sizes and latencies against the linked programs | m68k |

## L5 design (2026-12-05)

What may hold the library, and which of it can be recovered (guideline 4):

| Reference | Kind | When its task dies (TNA_REMOVED) | Expunge |
|---|---|---|---|
| an open (`lib_OpenCnt`) | abandoned if its task is gone | recovered: the dead task's opens are taken off, counted | refused while any live open |
| an endpoint | abandoned if its creator is gone, or let go: its creator closed its last open | marked orphaned; its own process stops the loop; reclaimed (freed) once stopped and no session pinned | refused while any endpoint, reason visible |
| a provider session | its wake task gone | registration dropped at once (no signal to a dead task); the endpoint's process declares it gone, not proven ended: posted and taken calls end (503), what was lent stays quarantined | refused while pinned; only `EpSessionGone(s, 1)` from the endpoint's owner proves it |
| a running call | not quiescent while its task lives | marked abandoned under `Forbid()`; no cancel signals the dead task; its block freed at unload | refused while a call runs |
| an idle call never disposed | no reference the library acts on | nothing | freed at unload: no opener is left who could reach it |

- Identity by `GetETaskID()`, never by address (principle 27). The hook runs in whoever removes the
  task, not under `Forbid()`, and must not wait: it marks under `Forbid()` and signals; the owner
  (an endpoint's process, or the next expunge) acts.
- Without task.resource, or for a notice missed: abandoned openers and creators are found by
  `FindTaskByPID()` when an expunge is asked.
- The reason an expunge was refused is visible (`Query`): live openers, endpoints, orphans not yet
  reclaimable, running calls, pinned sessions.
- **Not recoverable, and said**: a program that ends without closing, run from a shell whose
  process lives on (its opens and endpoints stay with a live task); a plain tool's code unloaded
  while its endpoint still calls it (the creator must stop it first; the library narrows the window
  by orphaning at the creator's last close and at its task's end, but cannot close it).

## Pending: revalidation on the current master

L1 and L2 were validated on images older than upstream/master `cf305037ad` (hosted master
`746c36819d` with #2364; m68k master `83004d5cc9`). To be repeated on the master build
(`tools/build-master.sh`) before L1 and L2 count as closed there, with the image's own SDK:

- [x] L1 `libtest` (`lib.script`), hosted and m68k
- [x] L2 `eptest` (`ep.script`), hosted and m68k
- [x] L2 `m1lib.script` with `wire.py`, and `m1.script` (linked) as control, hosted and m68k
- [x] L3 `trial.py C, D, A --lib` and `sesstest` (`sess.script`), hosted and m68k
- [x] L4 `calltest` (`call.script`), hosted and m68k
- [ ] L5 onwards: on the master build from the start

## Invariants carried over

[operation-lifecycle.md](../../docs/operation-lifecycle.md), above all: ownership is
transitive (4), unload when proven (26), started is not running (25), pay where used (22).
A library adds: **the opener may die.** ADR 006 holds: what it owned may be orphaned, counts
included; the library must refuse expunge then, and not guess.

## Open choices, with a recommendation

1. *Whose task runs an endpoint?* bsdsocket is per task. Recommended: a process the library
   makes for each endpoint, so that an application neither polls nor owns sockets. The
   plain tool's function still runs in a worker, so its code must stay until stop returns.
2. *Memory:* one block per endpoint, allocated by the library from a profile at create, nothing
   later. As now.
3. *Where do the sessions' blocks come from?* Recommended: the endpoint's block, sized at create.
4. *Calling convention:* TagItems for creation, plain vectors for the rest. Internal, revisable.
5. *Provider wake-up:* task and signal mask, not a callback into the provider's code; it is
   what both real providers do. To be tried in L3.

# Guidelines of the maintainer (2026-11-30)

1. *Execution:* a process for each endpoint to begin with; it must not become a lasting restriction of the public API.
   Endpoint, transport and provider stay apart.
2. *Memory:* allocated beforehand for each endpoint, configurable, in proportion to what is used; a simple application does not pay
   for a complex configuration. "Nothing later" is about **the library**: the transport (bsdsocket), the system
   (processes, DNS-SD) and providers allocate on their own, and that is to be said.
3. *Providers:* task and signal for asynchronous ones; the plain callback path stays, with its proportion.
4. *Expunge:* never while something is in use. References **abandoned by a task that died** are told apart from those of
   **operations not yet quiescent**: the first can be recovered, the second cannot. Evaluate `task.resource`
   (`AddTaskNotifyHook`, `FindTaskByPID`) as dnssd.library and CAMD 43 use it. Neither unsafe nor resident for ever.
5. *Regressions:* the tests and mutants of ISSUE-0017 stay as such. Kept on record: the 72 bytes, the call that never connected,
   real hardware, the conformance tool.
6. *ABI:* none; judged from real consumers over L1 to L6.
7. What is neutral inside (pool, sessions, accounts) gets no MCP name in a vector
   ([capability-layer.md](../../docs/capability-layer.md)).

# Success / failure criterion

- Success: no expunge while referenced, zero balance, the trial's answers unchanged.
- Failure: any use after unload; a special case for a model; a plain program that pays for
  sessions.

# Log

- 2026-11-30: created; waited for ADR 011 and the refactor.
- 2026-11-30: unblocked; plan written.
- 2026-11-30: design agreed with the guidelines above; **suspended before L1**.
- 2026-12-05: resumed at the maintainer's request. **L1 done**: the shell (`src/lib/mcplib.c`),
  22 checks of `libtest` pass on hosted (three runs) and m68k emulated (one run); load and unload
  keep no memory, against `version.library` and `nonvolatile.library` as controls. Images of
  master `746c36819d` (hosted, with #2364) and `83004d5cc9` (m68k), not the current master:
  [evidence](../research/2026-12-05-l1-library-shell.md). Next: L2; the core's few C functions
  (listed there) are the first question.
- 2026-12-05: **L2 done**: an endpoint through the library (vectors 6 to 25, TagItems to create,
  one block per endpoint, a process per endpoint, holds), no C library. `mcpserver` built through
  it: 37 of 37 protocol checks hosted; on m68k the same 35 of 37 as the linked server (two bounds
  calibrated on hosted). `eptest` 23 checks hosted and m68k, two endpoints of two programs, memory
  kept 0 against a control. Publication not yet through the library (refused there): a step after
  L6 in ISSUE-0014. [Evidence](../research/2026-12-05-l2-endpoint.md). Next: L3.
- 2026-12-05: **L3 done**: provider sessions by vectors instead of `mod_api` (endpoint's side
  `EpSession*`, provider's side `Prov*`, wake-up by signal, one checked handle), all in the
  endpoint's block, isolated per endpoint, surviving the loop safely. `trial.py C, D, A --lib`:
  28 answers, 0 differ, on hosted and m68k; providers' sources unchanged. `sesstest` 31 checks
  both. [Evidence](../research/2026-12-05-l3-sessions.md). Next: L4.
- 2026-12-05: **L4 done on hosted** (b61 and the master build): a client call through the library,
  independent of the endpoint; one owner task, cancellation by turn from any task, one arbitrated
  outcome per run, effect said. `calltest` (both races seen, consistent), `mcpcall` through the
  library in the trial (C, D, A: 28 of 28) and in `m1lib` (37 of 37).
  [Evidence](../research/2026-12-05-l4-client.md). m68k on the master build under way.
- 2026-12-05: master build `cf305037ad` (hosted and m68k) done. **Hosted revalidation on it
  passed**: L1 `libtest`, L2 `eptest` and `m1lib` + `m1` (37 of 37 each), L3 `sesstest` and trial
  C, D, A `--lib` (28 of 28 each), L4 `calltest`.
- 2026-12-05: **L1 to L4 revalidated on the master build `cf305037ad`, hosted and m68k.** On m68k
  two runs crashed (`CPU halted` about 40 s after boot) while the image had `pointer.prefs`:
  aros-matter B90 (Intuition, ECS, PR #2437 open); without the file, nine runs, none crashed. The
  m68k bench now runs without it. `calltest` recalibrated for m68k (see the L4 evidence).
  **L4 done.** Next: L5.
- 2026-12-05: **L5 implemented**; `lifetest` passes on hosted master (22 checks).
  [Evidence](../research/2026-12-05-l5-lifecycle.md). Pending: `lifetest` on m68k and the
  regression of L1 to L4 with the L5 library (`build/reval.sh`, run started), the 72 560 bytes.
  Suspension repetitions done: [repetitions](../research/2026-12-05-repetitions.md).
- 2026-12-05: **L5 done**: `lifetest` passes on hosted and m68k (master); L1 to L4 pass with the L5
  library on both (`libtest` and `eptest` brought to the L5 contract); the memory left by `lifetest`
  explained (first-use growth of the system, stdout's buffer in the measurement, a task removed
  from outside); the library keeps nothing. [Evidence](../research/2026-12-05-l5-lifecycle.md).
  Next: L6.
- 2026-12-05: **L6 done**: sizes and latencies against the linked programs, hosted and m68k.
  Server through the library not distinguishable from linked; the library's client about 2 to
  4 ms (4 %) more per call on m68k (per-run plat_init, a candidate for later); the library is
  monolithic, so one plain program alone pays more code than linked (principle 22): a design
  question for the ABI, recorded, not solved. [Evidence](../research/2026-12-05-l6-cost.md).
  **L1 to L6 done; to review.** Open for the ABI: the split of the library, async calls,
  publication through the library (ISSUE-0014, next).
- 2026-12-07: **closed with the maintainer's approval, as the internal library done.** No stable ABI
  is claimed.
  - **Later use:** the library carried publication and discovery (ISSUE-0014), ARDA,
    `mcptls.library` (T3), both protocol eras (D1 to D3), phase 1's bridge (`oca_caller_lib`),
    `mcp_hub` and the app in phases 1 and 2. Ash built it with Clang on two SDKs (the ABI checks
    passed) and ran it on real SMP hardware.
  - **Limitations kept:**
    - the ABI is provisional, with no public header;
    - the library is monolithic, so a plain program pays more code than linked (principle 22);
    - the client costs 2 to 4 ms more per call on m68k (per-run `plat_init`);
    - there are no asynchronous calls;
    - the two cases L5 states as not recoverable: a shell whose process lives on, and a plain
      tool's code unloaded before its endpoint stops.
  - **The public ABI's evolution** goes to [ISSUE-0030](ISSUE-0030.md) (backlog).
