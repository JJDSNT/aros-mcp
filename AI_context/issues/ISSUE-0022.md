---
id: ISSUE-0022
title: "Dual-era follow-ups: deferred protocol limitations of ISSUE-0021"
status: doing
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-08
blockers: []
depends_on: [ISSUE-0021]
---

# Why

ISSUE-0021 delivered dual-era MCP (2025-11-25 and 2026-07-28) through one shared core and closed
with these limitations stated ([ADR 013](../../docs/adr-013.md), notes
[D2](../research/2026-12-06-dual-era-d2.md) and [D3](../research/2026-12-06-dual-era-d3.md)).
None blocks the measured interoperability (the Python and TypeScript SDKs, server-everything,
Claude Code's own client). Each needs evidence before it is changed.

# Remaining transport and protocol work

Server, legacy era:
1. **A closed connection still cancels** a legacy request (2025-11-25 says it SHOULD NOT be taken
   as cancellation); there is no resumable stream to recover a dropped answer.
2. **`notifications/cancelled` is accepted (202) and not acted on**: without sessions request ids
   are not unique across clients.
   Evidence from a real client (2026-12-06, OpenCode pilot O4,
   [note](../research/2026-12-06-opencode-o3-o5.md)): the OpenCode engine v2.4.5 was set to
   `protocol: legacy`. When interrupted, it sends only `notifications/cancelled` and keeps the
   connection. The AROS tool then ran to its end, 15 s, and the engine logged the late answer.
   In `auto` mode the same engine negotiates 2026-07-28 and its cancel stops the tool. This is
   the evidence asked for before any change. A change needs a correlation design: request ids
   per client without sessions.
3. **No server-to-client features**: no GET stream (405), no sampling, elicitation, roots,
   logging or list-changed notifications.
4. 2025-06-18 and 2025-03-26 are answered with 2025-11-25 (the client decides); the deprecated
   HTTP+SSE transport (2024-11-05) is not served.

Client:
5. **A cancel during the probe or the handshake reports effect unknown** (the canceller does not
   know the run's phase); outcomes the run decides itself report effect none there.
6. **The stale rule for a cached modern era is a heuristic** on implementation-defined codes
   (-32000 to -32099 at 4xx); a modern server answering so makes the call probe again (nothing is
   replayed).
7. **One modern version**: a -32022 naming only later versions ends the run (`MCPR_ERA`); no retry
   with another modern version.
8. **No DELETE** ends a legacy session at dispose (decision 3 of D0); the server's idle expiry ends it.
9. A legacy server's requests or notifications inside an SSE answer are skipped, not answered.

Elsewhere:
10. No stdio era probing (with ISSUE-0019).
11. DNS-SD announces only the modern `proto-ver`.
12. On m68k, a per-run memory figure needs the call's own accounting: system free memory moves in
    AROSTCP's TIME_WAIT steps (D3).

# Validation steps

- [ ] Each item taken up only with a reproducible case and its test, without weakening the
  no-replay rule or the byte-identical modern answers.

# Log

- 2026-12-06: created at the close of ISSUE-0021 with its stated limitations.
- 2026-12-07: from ISSUE-0004, recorded here: the official tool's `sse-retry` (2025-11-25 client) fails.
  Our client does not reconnect by GET after a graceful SSE close; resumable legacy streams
  (item 1) are missing on the client side too. Two server warnings about no session id belong to
  items 1 and 3.

- 2026-12-08: stage D added bounded client resumption for an established legacy
  POST stream with a committed event ID. One GET uses the original authority,
  negotiated version, session, credentials and deadline. The POST is never
  repeated. The official `sse-retry` scenario passed all three checks. Legacy
  server resumption, explicit cancellation, unprompted streams and reverse
  requests remain open. [Qualification](../research/2026-12-08-stage-d-sse-resume.md)
