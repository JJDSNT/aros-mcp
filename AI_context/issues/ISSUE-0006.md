---
id: ISSUE-0006
title: "Choose a project license"
status: done
priority: high
type: docs
owner: jaime
milestone: none
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

The repository has no license, so nobody may reuse the code, and code from cMCP (MIT per its README) cannot be taken in with clear terms.

# What

Pick a license; consider AROS APL compatibility if upstreaming is a goal.

# Validation steps

- [x] LICENSE file
- [ ] headers policy

# Success / failure criterion

- Success: license file committed.
- Failure: code published without one.

# Log

- 2026-11-30: created.
- 2026-11-30: MIT chosen (maintainer allowed MIT or APL). Upstream submissions can be relicensed by the author.
