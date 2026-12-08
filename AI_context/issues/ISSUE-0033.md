---
id: ISSUE-0033
title: "Trace the mcpattach command-task signal retained after SECONDS"
status: accepted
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

The maintainer authorized this independent correction and its validation. Report its status at the stage B review.

## Hosted correction and control

The command task releases its per-task curl state after PAIR, including after a refused code.
A negative control built from the candidate with that cleanup removed returned the exact
`0x10000` Shell warning after PAIR plus SECONDS and on a refused PAIR. The fixed hosted
build returned 0 after PAIR plus SECONDS and TOKENFILE reuse plus SECONDS, with no warning
in either Shell or command output. The test used the pinned OpenCode4Aros 1.0.0 sources
and OpenCode v2.4.5 on the project GCC/SDK image.

The timer exit now distinguishes request allocation, device open and submitted I/O.
A build with an invalid unit injected at OpenDevice returned 20, with no bridge startup
or Shell signal warning. The sourced allocation now reaches DeleteIORequest on that path.
The original Ash QEMU/Clang lane and repeated GUI command runs remain independent checks.
[Evidence and commands](../research/2026-12-08-ash-validation-f5a7252.md)

The separate m68k example build is blocked in OpenCode4Aros 1.0.0's
`oc_aros_crash.c`, which includes the x86_64 exception context and collides
with the m68k SDK declaration. The MCP library and native m68k async fixture
build and run independently of that dependency.

The maintainer accepted the correction on 2026-12-08 within the demonstrated scope. The independent checks recorded above remain pending.
