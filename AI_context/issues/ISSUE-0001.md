---
id: ISSUE-0001
title: "Portable protocol core"
status: done
priority: critical
type: feature
owner: jaime
milestone: M0a
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

Nothing could be tested while the project was only documentation.

# What

`src/core`: JSON, schema subset, dispatch, HTTP head. No sockets, threads or allocation. Out: AROS, lifecycle, public ABI.

# Validation steps

- [x] unit tests under sanitizers
- [x] fuzzing
- [x] mutation check of the tests
- [x] JSONTestSuite and integer differential
- [x] socket answers validate against the official schema
- [x] m68k cross-compile and size
- [x] official conformance tool (ISSUE-0004)
- [ ] maintainer review

# Success / failure criterion

- Success: all steps checked.
- Failure: memory error, malformed answer, or a schema constraint silently ignored.

# Log

- 2026-11-30: implemented. [Evidence](../research/2026-11-30-m0a-evidence.md).
- 2026-11-30: conformance run; see [M1 to M3 evidence](../research/2026-11-30-m1-m3-evidence.md).
- 2026-12-07: **closed with the maintainer's approval** (the review of the six issues).
  - The core has been reused unchanged in architecture through L1 to L6, TLS, both protocol eras,
    phases 1 and 2 of the OpenCode pilot, and Ash's Clang builds on two SDKs.
  - Limitations kept: no conformance is claimed. The official tool passes only the checks of what
    is implemented; prompts, resources and the other primitives are out of scope. The conformance
    work stays in [ISSUE-0004](ISSUE-0004.md), open (the Inspector has never been run).
