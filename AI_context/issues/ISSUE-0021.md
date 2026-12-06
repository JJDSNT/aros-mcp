---
id: ISSUE-0021
title: "Dual-era MCP: 2025-11-25 and 2026-07-28, client and server, one shared core"
status: done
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
- [x] D2 accepted
- [x] D3 accepted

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
  arguments and a provider's deferred answer, 12 checks, 0 failures (first written as 15 here and
  in commit `fab1738`; corrected); `make test` 13 suites green.
  m68k: `mcp_server.o` 9 201 -> 10 816 bytes of text (+1 615).
- 2026-12-06: `44a4c2b` restores `posix_server`'s third worker, lost when D1 inserted the
  `NOLEGACY` switch between the `SMALL` test and its `else`.
- 2026-12-06: **D2 done** (client), [note](../research/2026-12-06-dual-era-d2.md). One run routine
  (`mcp_run_call`) for mcp.library and the linked `mcpcall`, replacing their two copies of
  list-then-call. Auto (default) probes once with `server/discover`, legacy initializes and keeps a
  minted session, modern is unchanged. Nothing asked for is sent twice: a stale era or session
  ends the run with `STALE` (effect none), and only `tools/list` or `server/discover` are sent again
  in the same run; a legacy 404 re-initializes without a probe. `MCPC_Era`, `MCPR_STALE` 14,
  `MCPR_ERA` 15, `MCPQC_ERA`/`PROBES`/`INITS`; `mcpcall` `MCP_ERA`. Tests: `test_client` 624;
  `era_client_check.py` 58 under ASan and 58 under TSAN (our server dual and modern-only, a
  legacy stub with counters, the Python SDK server, server-everything, servers changing era,
  deadline and cancel in probe and handshake); `era_tls_check.py` 11; `make test`, `make test-tls`
  green. m68k: mcp.library +3 064 bytes of text.
- Deferred protocol limitations (moved to ISSUE-0022 at the close): a cancel during
  probe or handshake reports effect unknown; the cached-modern stale rule is a heuristic on
  `-32000..-32099`; one modern version, no retry on `-32022`; no DELETE of a legacy session;
  no legacy server-to-client features (GET stream, sampling, elicitation, roots); legacy
  `notifications/cancelled` taken and not acted on, and a closed connection still cancels (D0);
  no stdio era probing (ISSUE-0019).
- 2026-12-06: **D3 done**, [note](../research/2026-12-06-dual-era-d3.md). Hosted AROS, both roles
  through mcp.library, four endpoints (dual and modern-only, plain and TLS): AROS calls AROS in
  each mode with one probe or one initialize per call lifetime and memory back; the Python and
  TypeScript SDK clients served by the AROS endpoints; **Claude Code 2.1.337's own MCP client**
  connected to the AROS endpoint and called `list_volumes` natively, getting the AROS volumes
  (it chose the modern era against the dual endpoint, and falls back to `initialize` when
  refused); 33 checks, 0 failures. m68k plaintext: 20 of 21 checks; the failed one was a free-memory
  window that landed on an AROSTCP TIME_WAIT step (measured with `eramem.script`: era-independent
  steps, returned later; nothing per run in the call); the check now tolerates one stack step on
  m68k. ADR 013 proposed. Regression green (`make test`, `make test-tls`, `make test-era`,
  `make test-era-tls`).
- 2026-12-06: **closed.** The deferred protocol limitations moved to
  [ISSUE-0022](ISSUE-0022.md) (backlog). ISSUE-0020 stays deferred.
- 2026-12-06 (after the close): **era observability**, [ADR 014](../../docs/adr-014.md) proposed,
  [evidence](../research/2026-12-06-era-observability.md). O4 found that neither side could tell
  which era was negotiated. The server now counts answered requests by era (`MCPE_MODERN`,
  `MCPE_LEGACY`, `MCPE_VERSION_REFUSED`; net task, nothing per client). The client keeps why its
  era was chosen, its fallbacks and its resets with reasons (`MCPQC_ERA_WHY` to
  `MCPQC_RESET_CODE`). Provisional, private tags; no allocation, lock or atomic added.
  `make test-era` 166 PASS (ASan, TSAN). Hosted O4: `auto` 6 modern and 0 legacy on a dual
  endpoint. m68k compiled.
