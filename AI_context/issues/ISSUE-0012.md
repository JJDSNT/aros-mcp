---
id: ISSUE-0012
title: "Shared mcp.library and expunge"
status: backlog
priority: high
type: feature
owner: jaime
milestone: M2
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: [ISSUE-0015, ISSUE-0016]
---

# Why

M2 asks for expunge safety; today the code is linked into each program. ADR 009 asked for prototype evidence first, which now exists.

# What

Internal, unstable library over the same core: open, close, expunge refused while anything is referenced.

# Validation steps

- [ ] expunge attempted with active client and server
- [ ] opener count balanced over repeated use
- [ ] memory balance

# Success / failure criterion

- Success: no expunge while referenced and zero balance.
- Failure: any use after unload.

# Log

- 2026-11-30: created.
- 2026-11-30: waits for proposed ADR 011; items 1 to 3 of docs/provider-model.md come first.
