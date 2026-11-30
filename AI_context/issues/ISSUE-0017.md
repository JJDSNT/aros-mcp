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
- [ ] trim what a plain program pays (+3085 bytes of text on m68k since before ADR 011)
- [ ] fairness where there is one worker
- [ ] low-memory machine and real hardware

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
