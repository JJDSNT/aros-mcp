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

Stages, proposed in [D0](../research/2026-12-06-dual-era-d0.md), approved 2026-12-06 with the four
decisions and the stated cancellation limitation:

- **D1** server: legacy era in the shared dispatcher (stateless, no sessions minted).
- **D2** client: dual-era calls (HTTP probe and fallback, legacy handshake, session honoured when a
  legacy server mints one, era cached per call).
- **D3** AROS integration and closing validation (Claude Code's native MCP client on the AROS
  endpoint; m68k plaintext).

# Validation steps

- [x] D0: specification differences, cMCP v0.12.0 evaluated, strategies, reuse decision, stages
- [x] D1 accepted (criteria in D0 section 6)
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
- 2026-12-06: approved (maintainer): D1 to D3, the four decisions (legacy served by default with a
  switch; legacy requests without proof of initialize; no client DELETE at first; the SDKs as
  test-only dependencies) and the cancellation limitation. Added: automatic era fallback must
  never replay a potentially side-effecting operation; native Claude Code interoperability is a key
  acceptance criterion.
- 2026-12-06: **D1 done** (server). One dispatcher: either modern `_meta` key makes a request
  modern (today's rules unchanged); without them, `initialize`, or a header of 2025-11-25 or none,
  is legacy; another header version gets `-32022` naming both versions. Legacy: `initialize`
  answers 2025-11-25, `ping`, `notifications/initialized` 202, results without the modern fields,
  `structuredContent` only for an object, JSON-RPC errors in HTTP 200, no header mirroring, no
  session minted. The era is told through the token and kept in the job, so a provider's late
  answer is shaped for it. Switch: `MCPA_Legacy` (default TRUE), `mcpserver NOLEGACY`. Tests:
  `test_core` runs the old suites modern-only (unchanged expectations) and dual, plus a legacy
  suite and a byte-parity check of 27 modern requests (identical except the version lists);
  `make test-era`: Python SDK 2.3.0 in modes legacy, auto, 2026-07-28 and the TypeScript SDK
  1.32.2 (legacy) against `posix_server` dual and modern-only, tools/list, tools/call, invalid
  arguments and a provider's deferred answer, 15 checks, 0 failures; `make test` 13 suites green.
  m68k: `mcp_server.o` 9 201 -> 10 816 bytes of text (+1 615).
