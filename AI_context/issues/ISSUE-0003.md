---
id: ISSUE-0003
title: "Read-only server on hosted AROS"
status: done
priority: critical
type: feature
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0001, ISSUE-0002]
---

# Why

First proof on AROS.

# What

Plain executable over bsdsocket.library, loopback by default, one connection at a time, real `list_volumes`. Not a shared library yet. Out: DNS-SD, TLS, mutation.

# Validation steps

- [x] run `tests/host/wire.py` checks against it
- [x] volume names with Latin-1 characters
- [x] repeated start and stop without memory loss
- [ ] Ctrl-C during idle, read and write

# Success / failure criterion

- Success: wire checks pass against hosted AROS and memory returns to baseline.
- Failure: core changes needed for AROS, or leaks.

# Log

- 2026-11-30: created.
- 2026-11-30: hosted: 37 wire checks, loop balances to 0 bytes over 100 starts. Ctrl-C tested idle and with running work on the host; on AROS only idle.
- 2026-12-07: **closed with the maintainer's approval.**
  - **Later evidence:** the revalidation on the master build (hosted and m68k, 37 of 37); Ash on
    real hardware (Dell Latitude E6320, SMP: 5 accepted, 5 done, 0 failed); stopped with Ctrl-C
    during running work in many hosted benches, last in O10 G3 (clean stop, counters consistent);
    start/stop cycles on m68k (O6).
  - **Limitation kept:** Ctrl-C at the exact instant of a `send()` or `recv()` was never isolated
    deterministically. The benches cover running work, not that instant.
