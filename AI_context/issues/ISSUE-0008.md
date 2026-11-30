---
id: ISSUE-0008
title: "m68k run-time cost"
status: backlog
priority: medium
type: test
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: [ISSUE-0003]
---

# Why

Cross-compiled size says nothing about latency or real stack use.

# What

Run the core tests on emulated m68k AROS; measure time per request and stack high-water mark.

# Validation steps

- [ ] test_core passes on m68k (endianness, alignment)
- [ ] latency with default limits
- [ ] worst case of duplicate-key detection

# Success / failure criterion

- Success: numbers with machine and settings recorded.
- Failure: worst case unbounded or stack overflow.

# Log

- 2026-11-30: created.
