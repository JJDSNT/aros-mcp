---
id: ISSUE-0003
title: "Read-only server on hosted AROS"
status: backlog
priority: critical
type: feature
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: [ISSUE-0001, ISSUE-0002]
---

# Why

First proof on AROS.

# What

Plain executable over bsdsocket.library, loopback by default, one connection at a time, real `list_volumes`. Not a shared library yet. Out: DNS-SD, TLS, mutation.

# Validation steps

- [ ] run `tests/host/wire.py` checks against it
- [ ] volume names with Latin-1 characters
- [ ] repeated start and stop without memory loss
- [ ] Ctrl-C during idle, read and write

# Success / failure criterion

- Success: wire checks pass against hosted AROS and memory returns to baseline.
- Failure: core changes needed for AROS, or leaks.

# Log

- 2026-11-30: created.
