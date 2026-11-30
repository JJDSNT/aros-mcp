---
id: ISSUE-0009
title: "Early read-only MidiHub tool"
status: backlog
priority: medium
type: feature
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: [ISSUE-0003]
---

# Why

A real consumer tests the tool interface before the ABI freezes; the roadmap has it at M5.

# What

One read-only tool listing CAMD endpoints. Proposal: needs a roadmap change. No real-time path.

# Validation steps

- [ ] maintainer accepts the roadmap change
- [ ] tool built outside the core

# Success / failure criterion

- Success: tool needs no core change, or the needed change is recorded.
- Failure: protocol work enters the MIDI path.

# Log

- 2026-11-30: created.
