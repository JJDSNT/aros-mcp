---
id: ISSUE-0016
title: "Evaluate application.library before any new registry"
status: ready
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
