---
id: ISSUE-0021
title: "Dual-era MCP: 2025-11-25 and 2026-07-28, client and server, one shared core"
status: doing
priority: critical
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0013]
---

# Why

Our endpoint and client speak only 2026-07-28. Most deployed MCP clients still speak the
handshake revisions: in ISSUE-0018 Claude Code's own MCP client could not connect, and the agent
had to learn the modern protocol by hand with curl. The maintainer (2026-12-06) made dual-era support
the priority after TLS: maximise interoperability without two protocol implementations, keeping
the modern path stateless and adding legacy session handling only where required.

# What

Stages, proposed in [D0](../research/2026-12-06-dual-era-d0.md) and awaiting approval:

- **D1** server: legacy era in the shared dispatcher (stateless, no sessions minted).
- **D2** client: dual-era calls (HTTP probe and fallback, legacy handshake, session honoured when a
  legacy server mints one, era cached per call).
- **D3** AROS integration and closing validation (Claude Code's native MCP client on the AROS
  endpoint; m68k plaintext).

# Validation steps

- [x] D0: specification differences, cMCP v0.12.0 evaluated, strategies, reuse decision, stages
- [ ] D1 accepted (criteria in D0 section 6)
- [ ] D2 accepted
- [ ] D3 accepted

# Success / failure criterion

- Success: reference clients and servers of both eras (Python SDK 2.3.0 dual-era, TypeScript SDK
  legacy, Claude Code) interoperate with our server and client; modern answers byte-identical to
  before; one dispatcher and one client path.
- Failure: a second protocol stack, a server session table without a feature that needs it, or
  a modern behaviour changed to fit legacy.

# Log

- 2026-12-06: created. D0 done: [evaluation](../research/2026-12-06-dual-era-d0.md). Spec pinned
  at `e1effa02221f`, cMCP v0.12.0 `68ebf1d`. No cMCP source taken (its era code works on an
  allocated JSON tree, a second infrastructure beside ours); its rules, criterion and conformance
  method taken. Our legacy server would mint no session (a 2025-11-25 MAY). Stages D1 to D3 and
  four questions put to the maintainer.
