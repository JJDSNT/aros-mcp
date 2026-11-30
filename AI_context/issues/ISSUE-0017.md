---
id: ISSUE-0017
title: "Refactor for the provider contract (R1 to R5, R7)"
status: doing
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
- [ ] real hardware (68000, true low memory)
- [ ] allocation failures injected at start
- [ ] client follows list cursors
- [ ] a deadline for the provider?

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
