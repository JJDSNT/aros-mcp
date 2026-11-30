---
id: ISSUE-0002
title: "Request ownership state machine"
status: review
priority: critical
type: feature
owner: jaime
milestone: M0b
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

ADR 005 and the M0 invariants need executable evidence before any vector exists.

# What

CREATED, QUEUED, RUNNING, TERMINAL, RECLAIMED with a separate cancel flag and reference counts; platform lock and signal behind a small interface. HTTP disconnect is the cancel signal. Out: AROS tasks.

# Validation steps

- [x] exhaustive exploration of small interleavings
- [x] cancel versus complete versus timeout races under TSan
- [ ] failure of every allocation
- [ ] shutdown with queued and running work; expunge refused while referenced
- [x] mutants for each invariant

# Success / failure criterion

- Success: exactly one terminal outcome and no free while referenced, in every explored interleaving.
- Failure: any double terminal, leak or use after free.

# Log

- 2026-11-30: created.
- 2026-11-30: `mcp_pool`: 416904 schedules, TSan clean, pool mutants killed. No allocation inside, so allocation failure does not apply. Expunge waits for the shared library (ISSUE-0012).
