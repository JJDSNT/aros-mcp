---
id: ISSUE-0005
title: "subscriptions/listen versus ADR 004"
status: ready
priority: high
type: research
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

The specification overview says all implementations MUST support the message patterns, which include subscribe and notify; over HTTP that needs an SSE response. ADR 004 defers SSE. We answer 404 / -32601 and advertise no `listChanged`.

# What

Decide: implement a minimal listen stream, or document the deviation. Refs: `basic/index.mdx`, `basic/patterns/subscriptions.mdx`.

# Validation steps

- [ ] ask or search upstream for the intended reading
- [x] see what the official tools require (ISSUE-0004)
- [ ] amend ADR 004

# Success / failure criterion

- Success: ADR 004 states the normative position explicitly.
- Failure: M1 is called conformant while this is open.

# Log

- 2026-11-30: created.
- 2026-11-30: the official tool marks the subscription checks SKIPPED ("not applicable") when no subscription-delivered capability is advertised. Evidence, not a ruling on the text of the specification.
- 2026-11-30: also architectural: providers that come and go need change notification, or
  clients that ask again (item 7 of docs/provider-model.md).


## Stage D planning

The [stage D plan](../../docs/client-execution-and-transports.md#stage-d-bindings-and-qualification)
includes the applicable Streamable HTTP streaming and protocol work for this
issue. Keep the existing capability advertisement and fixture limitations
until the behavior is implemented and exercised.
