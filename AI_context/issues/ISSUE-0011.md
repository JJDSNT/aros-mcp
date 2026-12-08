---
id: ISSUE-0011
title: "Client multi round-trip requests"
status: ready
priority: medium
type: feature
owner: jaime
milestone: M2
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

The client treats `input_required` as invalid. The official scenario sep-2322-client-request-state passes 2 of 5.

# What

Echo `requestState` with a new id; refuse input requests whose capability was not declared.

# Validation steps

- [ ] scenario passes 5 of 5
- [ ] bounded number of rounds

# Success / failure criterion

- Success: scenario passes.
- Failure: unbounded retries.

# Log

- 2026-11-30: created.


## Stage D planning

The [stage D plan](../../docs/client-execution-and-transports.md#stage-d-bindings-and-qualification)
includes the applicable Streamable HTTP streaming and protocol work for this
issue. Keep the existing capability advertisement and fixture limitations
until the behavior is implemented and exercised.
