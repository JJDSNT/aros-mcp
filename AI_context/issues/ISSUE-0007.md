---
id: ISSUE-0007
title: "Compare with cMCP modules"
status: backlog
priority: medium
type: research
owner: jaime
milestone: M0
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

Required by M0. The core now exists, so the comparison can be measured.

# What

Pinned cMCP commit: license notices, modern-path correctness, m68k size of the equivalent modules. Out: porting.

# Validation steps

- [ ] same JSONTestSuite and fuzz inputs
- [ ] m68k object size

# Success / failure criterion

- Success: table of measured differences and a recorded decision.
- Failure: decision without measurements.

# Log

- 2026-11-30: created.
