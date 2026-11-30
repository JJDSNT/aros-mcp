---
id: ISSUE-0017
title: "Refactor for the provider contract (R1 to R5, R7)"
status: done
priority: critical
type: feature
owner: jaime
milestone: none
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: [ISSUE-0015]
---

# Why

ADR 011 is adopted. The shared library and any public API wait for this.

# What

Sessions, deferred answers, PROVIDER_GONE, quarantine, effect of failed calls, change
marks, in a module that plain programs do not link. Models A, C and D stay open; no ABI.

# Validation steps

- [x] model tests first, exhaustive, with mutants
- [x] C end to end on host (ASan, TSan) and hosted AROS
- [x] D, synchronous module
- [x] incremental text, memory, stack and latency, hosted and m68k emulated
- [x] D with deferred answers
- [x] A with more than one endpoint (R13: no static state in loop and platform)
- [x] end-of-task hook beside the search by id
- [x] workers shared fairly with synchronous providers
- [x] buffers per endpoint configurable, with profiles and refusal to start when the lists do not fit
- [x] cumulative limits by session, account and endpoint; reconnection, late answers, endpoint stop with memory lent, healthy providers served
- [x] accounts assigned by the endpoint, serial of each taking, explicit recovery, collective exhaustion
- [x] plain programs link none of it (`make check-plain`)
- [x] plain and deferred tools mean the same (parity test)
- [x] resources, failures, quarantine and past apart; identity of an operation over its whole life
- [x] CAMD and ARexx providers, small and real, one contract (hosted, m68k emulated)
- [x] plain program: +3190 bytes examined and accepted; programs link from an archive (-11.8 KB)
- [x] one worker: measured, deferred calls no longer queue twice; the bound that stays is stated
- [x] many providers: 128; the list goes in pages
- [x] memory pressure: 700 KB left, hosted and m68k emulated
- [x] principles: [operation-lifecycle.md](../../docs/operation-lifecycle.md)
- [x] client follows list cursors; a provider is told the limit; every failure point of a start
- [x] trial of ADR 011: one source as C, D and A, two domains, hosted and m68k emulated
- [x] deadlines on a monotonic clock; a worker that cannot run fails the start

Moved, not done here: real hardware and a real small machine (ISSUE-0008, gate M4).

# Closing criteria

Written before the last runs, except where a number was already known; those are marked.

| Criterion | Bound | Measured |
|---|---|---|
| one worker: a deferred call waits no longer than a plain one plus the plain tool running | 600 + 200 ms | 801 ms (median, 8 calls; *known before*) |
| two workers: listings and deferred calls not held by plain tools | below 1/10 of the tool | 2 to 3 ms of 200 |
| plain program links none of sessions, accounts, quarantine | no symbol | 0 (`make check-plain`, and `nm` on AROS) |
| plain path on m68k | at most 15% over before ADR 011, 10% of the program (*known before*) | 14.3%, 7.9% (25568 of 22360, 3208 of 40664) |
| real providers | same answers in C, D and A, no special case | 27 of 27, six times |
| what a faulty provider leaves | exactly what it holds | one program in the case of a message never returned |
| every rule has a mutant, all killed | all | 199 of 199 |
| start under failure | refused, nothing left, starts again | 36 points |

# Success / failure criterion

- Success: one contract serves A, C and D, with costs known, and a plain program pays
  close to nothing.
- Failure: a special case for one model inside the contract.

# Log

- 2026-11-30: first stage; [evidence](../research/2026-11-30-provider-cost.md). The model found
  a defect of its author: the effect of a call consumed and then cancelled was reported
  unknown although it was known.
- 2026-11-30: second stage; see the second half of the evidence. Limits are charged to accounts, not to
  claimed names; all unrecognised providers share one.
- 2026-11-30: third stage: serial per taking, recovery policy, assignment by the endpoint without any
  registry (how evidence is gathered is left to ISSUE-0016).
- 2026-11-30: fourth stage; evidence in the last part of the same note.
- 2026-11-30: fifth stage and closing criteria.
- 2026-11-30: `limit_ms` became `left_ms` (what is left, the queue deducted, plain tools too); trial of 28 calls with
  time bounds of its own, 28 of 28 in C, D and A **hosted**; the m68k runs of 27 calls were before that and on an
  AROS without #2305.
- 2026-11-30: closed by the maintainer, within its documented coverage, then the project was **suspended**. To be repeated on
  a current AROS before L1: see [environments](../research/2026-11-30-environments.md).
