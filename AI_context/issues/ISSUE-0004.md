---
id: ISSUE-0004
title: "Official conformance tool and Inspector"
status: blocked
priority: high
type: test
owner: jaime
milestone: M0a
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: ["installing and running the npm packages was denied by the session permission mode; needs the maintainer"]
depends_on: []
---

# Why

Our own tests share our own reading of the specification.

# What

Run the official conformance tool and a pinned Inspector against `build/posix_server`. Seen on npm: conformance 0.1.16 (latest), 0.2.0-alpha.12; Inspector 2.17.0. Whether they cover 2026-07-28 was not checked.

# Validation steps

- [ ] confirm 2026-07-28 coverage
- [ ] record versions and every failing scenario
- [ ] revisit HTTP status of application errors

# Success / failure criterion

- Success: every applicable scenario passes, or the failure has an issue.
- Failure: unexplained failure.

# Log

- 2026-11-30: created.
