---
id: ISSUE-0010
title: "Tool security MUSTs"
status: review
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

- [x] denied tool is neither listed nor callable
- [x] rate bound test
- [ ] plaintext HTTP stays on loopback

# Success / failure criterion

- Success: each MUST has a test or a documented deviation.
- Failure: any non-loopback exposure before this closes.

# Log

- 2026-11-30: created.
- 2026-11-30: exposure default deny, rate bound with 429, output escaped and forced to UTF-8, Host and Origin checks. Authentication does not exist: LISTEN beyond loopback stays a bench feature.
