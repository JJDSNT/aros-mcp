---
id: ISSUE-0010
title: "Tool security MUSTs"
status: backlog
priority: high
type: feature
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

`server/tools.mdx` requires servers to implement access controls, rate limit calls and sanitize outputs. Only input validation exists.

# What

Per-tool exposure policy (default deny), a call rate bound, and a written rule for output text.

# Validation steps

- [ ] denied tool is neither listed nor callable
- [ ] rate bound test
- [ ] plaintext HTTP stays on loopback

# Success / failure criterion

- Success: each MUST has a test or a documented deviation.
- Failure: any non-loopback exposure before this closes.

# Log

- 2026-11-30: created.
