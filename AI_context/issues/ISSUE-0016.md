---
id: ISSUE-0016
title: "Evaluate application.library before any new registry"
status: doing
priority: high
type: research
owner: jaime
milestone: none
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

Registration and activation must build on what AROS has before anything new is
introduced.

# What

Evaluate `application.library` first, then other native mechanisms (public message
ports, commodities, ARexx ports, the services started at boot, library and
datatypes style modules) for: presence, identity, descriptor, activation, message
exchange, death of the owner. **Out:** choosing or implementing.

## First reading, upstream 83004d5cc9 (source only, nothing run)

- Registers **running** applications under a name with an optional URL identifier,
  which gives unique identifiers such as `name_1.url`; also description and program
  path (`REGAPP_*`, `GetApplicationList`).
- An application with `REGAPP_AppNotifications` hears others register and unregister.
- Messages are copies, replied to the library; the custom message is one text
  string, one way, with no answer to the sender. Not a call mechanism by itself.
- No field for arbitrary attributes or capabilities was seen.
- `app_Reap()` frees replied messages; the entry of an owner that died without
  unregistering was **not** seen to be removed. `UnregisterApplication()` must be
  called by the registering task for its port to be freed.
- Nothing seen about starting an installed program that is not running.
- The header says names follow the AmigaOS 4 API so that its programs build, hence
  extensions would be an upstream matter with compatibility constraints.
- Few users in the tree outside the library: the notifications program and its
  preferences, and a test.

# Validation steps

- [ ] the reading above verified by running it on hosted AROS, including a dead owner
- [ ] same questions answered for the other mechanisms
- [ ] table: need, existing mechanism, gap, smallest way to fill it

# Success / failure criterion

- Success: each need of provider-model.md has a native mechanism or a proven gap.
- Failure: a new registry is proposed without that table.

# Log

- 2026-11-30: created at the maintainer's request.
- 2026-11-30: run on hosted AROS (`tests/aros/apppresence`, library 1.0): register, list,
  notification of arrival and departure, instance names (`Holder`, `Holder_1`) work. **A
  registration outlives its owner**: a process that ends normally without
  unregistering stays listed, its port too, its task gone; a flush does not help, no
  departure is announced, the name stays taken. Seen in 2 of 2 runs. Crashes not tested.
  Any task can remove it by id. Recorded independently as aros-matter ISSUE-0010.
  So far: fit to announce presence of well-behaved applications; presence listed here
  is no proof of life, and a message must not be sent on that basis alone. It is not
  assumed to take the registration of MCP capabilities.
- 2026-11-30: a fix in the library looks possible (maintainer's question). `FindTaskByPID()`
  on `et_UniqueID` tells an ended owner from a new task at the same address, and is what
  `dnssd_server.c` uses for its sessions. See aros-matter ISSUE-0010. It also suits the
  "provider gone" outcome of exercise E2, whatever the mechanism. A task that crashed
  but is left suspended still exists, so it is not covered.
- 2026-11-30: correction: `dnssd_server.c` uses the end-of-task hook of task.resource first and
  the search by id as recovery. The cleanup design is in aros-matter ISSUE-0010.
- 2026-11-30: presence by task id tried in `provtest` (hosted): a provider that ended was found
  and its session closed within 100 ms. `task.resource`, which has the end-of-task hook, is
  in the m68k boot lists (upstream 83004d5cc9, read). The other mechanisms are still to do.


## Consumer and Exec review relevance

During the D checkpoint review, compare native presence, identity, discovery
and activation mechanisms against exercised MCP and agents use cases. Account
for owner loss and how a candidate mechanism hands out a live endpoint
reference. Existing presence evidence does not establish endpoint authority
or liveness. This remains an investigation of native reuse. A mandatory
application.library dependency and a new registry are outside this decision.
Raise concrete impacts on public identity, acquisition, ownership or lifecycle
before E. If there are none, continue independently of ABI stabilization.
[Consumer review](../../docs/consumer-integration-review.md#issue-0016-and-the-exec-discovery-boundary)
