---
id: ISSUE-0033
title: "Trace the mcpattach command-task signal retained after SECONDS"
status: open
priority: medium
type: defect
owner: jaime
milestone: none
created_at: 2026-12-08
updated_at: 2026-12-08
blockers: []
depends_on: []
---

Ash reported Shell's unfreed mask `0x10000` on QEMU x86_64 after a normal
`mcpattach SECONDS` run on `f5a7252`. Determine the allocation owner from a
native trace. The pinned port's task TLS cleanup is missing on the command
task's curl PAIR path. The connection to Ash's exact run is unverified.
Track the distinct timer-open failure unwind in the same application.
Compare pairing and token reuse, GUI and headless, normal and startup
failure paths. Require no retained signal in repeated Shell invocations.
Coordinate any dependency repair with OpenCode4Aros. This investigation
can proceed independently of the library ABI and new bindings.
[Source trace and reproduction plan](../research/2026-12-08-ash-validation-f5a7252.md)
