---
id: ISSUE-0002
title: "Request ownership state machine"
status: done
priority: critical
type: feature
owner: jaime
milestone: M0b
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

ADR 005 and the M0 invariants need executable evidence before any vector exists.

# What

CREATED, QUEUED, RUNNING, TERMINAL, RECLAIMED with a separate cancel flag and reference counts; platform lock and signal behind a small interface. HTTP disconnect is the cancel signal. Out: AROS tasks.

# Validation steps

- [x] exhaustive exploration of small interleavings
- [x] cancel versus complete versus timeout races under TSan
- [x] failure of every allocation: not applicable, the pool allocates nothing (log, 2026-11-30)
- [x] shutdown with queued and running work; expunge refused while referenced: L5 `lifetest`, hosted and m68k ([ISSUE-0012](ISSUE-0012.md)); a server stopped during a running call (O10 G3, `cancelled 1`, clean stop)
- [x] mutants for each invariant

# Success / failure criterion

- Success: exactly one terminal outcome and no free while referenced, in every explored interleaving.
- Failure: any double terminal, leak or use after free.

# Log

- 2026-11-30: created.
- 2026-11-30: `mcp_pool`: 416904 schedules, TSan clean, pool mutants killed. No allocation inside, so allocation failure does not apply. Expunge waits for the shared library (ISSUE-0012).
- 2026-12-07: **closed with the maintainer's approval.** The two unchecked steps are answered by later
  evidence (above).

## Explicit cancellation versus interruption by disconnection (kept apart)

- **The pool:** it holds one cancel flag. Two different events reach it, and the record keeps
  them apart.
  - **An explicit cancellation:** someone asked the operation to stop. Examples are the engine's
    interrupt, `McpCallCancel` from another task, or a deadline.
  - **An interruption by disconnection:** the peer went away. Nobody asked for the stop, and the
    outcome is reported as such: O10 G3 recorded `closed (effect unknown)`, not `cancelled`.
- **The server, by protocol era**
  ([D0](../research/2026-12-06-dual-era-d0.md), [ISSUE-0022](ISSUE-0022.md)):
  - **2026-07-28 (modern):** closing the response stream is the cancellation. A disconnection
    cancels, as the era says. The engine's interrupt in `auto` mode stopped the tool (O4), and in
    O10 G3 the server counted `cancelled 1`.
  - **2025-11-25 (legacy):**
    - the era says a disconnection SHOULD NOT be taken as cancellation; cancellation is
      `notifications/cancelled`;
    - this server still cancels a legacy request when its connection closes (no resumable
      stream);
    - it accepts `notifications/cancelled` (202) and does not act on it, because without sessions
      request ids are not unique across clients;
    - evidence (O4): the engine set to `protocol: legacy` sent only `notifications/cancelled`, and
      the tool ran to its end;
    - recorded as a deviation in ISSUE-0022, open. A change needs a correlation design.
- **The client:** a cancel reports effect unknown, even when it lands during the probe or the
  handshake (D2). An outcome the run decides itself reports effect none.
