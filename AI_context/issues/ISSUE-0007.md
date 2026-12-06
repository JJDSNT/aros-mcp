---
id: ISSUE-0007
title: "Compare with cMCP modules"
status: backlog
priority: medium
type: research
owner: jaime
milestone: M0
created_at: 2026-11-30
updated_at: 2026-12-06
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
- 2026-12-06: part answered by ISSUE-0021 D0 ([evaluation](../research/2026-12-06-dual-era-d0.md)):
  cMCP v0.12.0 `68ebf1d` pinned, MIT, m68k text sizes of its JSON, era, RPC, HTTP and schema
  modules beside ours, and a recorded decision for the dual-era work: no cMCP source enters the
  tree (allocated JSON tree, pthreads, fork, curl), rules and test method reused. Still open here:
  the same JSONTestSuite and fuzz inputs on both JSON parsers.
