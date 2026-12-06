---
id: ISSUE-0020
title: "TLS follow-ups: m68k entropy and latency, connection blocking, provisioning, packaging"
status: backlog
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0013]
---

# Why

ISSUE-0013 closed with TLS working on hosted AROS, server and client, through mcp.library
([T5](../research/2026-12-06-tls-t5.md)). What it left is collected here so that it is not lost.
**Not scheduled before the dual-era work** (maintainer, 2026-12-06); revisit as needed.

# What (from the T5 list of limitations)

- **m68k entropy**: the image has no entropy.resource, so TLS refuses there. Whose matter it is
  (the CRT's entropy, see the entropy.resource work) is to be agreed upstream, not solved here by
  a weaker source.
- **Handshake latency on m68k**: about 20 s in the emulator (T1). Candidates to measure first:
  ECDHE-ECDSA P-256 only, session resumption (also for calls, each run a full handshake now),
  mbedTLS's ECP options. Measure before deciding.
- **Connection blocking**: a handshake blocks the other connections of its endpoint (one task).
  Options: an mbedTLS restartable ECC, a worker for the handshake, or a limit, each with its cost.
- **Cancellation granularity**: a cancel or deadline waits for a computing step (restartable
  operations would also shorten it).
- **Certificate provisioning and trust**: who makes keys on AROS and with what entropy; where a
  client gets the authority of a discovered endpoint; a system store, revocation, client
  certificates: each only on a real need.
- **Lifecycle tests**: abnormal task removal inside mbedTLS's locked sections, and a call whose
  runner dies with a live client (block left on purpose, ADR 006): no test yet.
- **Reporting**: a timeout or cancel during the handshake could report effect `MCPF_NONE`.
- **Packaging**: `mcptls.library` installed beside mcp.library; the private mbedTLS against the
  upstream candidates U1 to U4.

# Success / failure criterion

- Success: each item either done with reproducible evidence or explicitly dropped with a reason.
- Failure: weakening verification or entropy to make a number or a platform work.

# Log

- 2026-12-06: created at the close of ISSUE-0013 (T5).
- 2026-12-06: Independent source and bench evidence for shared TLS in [R1–R3 research](../research/2026-12-06-shared-tls-r1-r3.md). Issue priority and scope remain governed by the existing plan.
- The [native implementation comparison](../research/shared-tls-infrastructure.md#decision-criteria-from-the-two-native-implementations) records the parity and benefit criteria for any future migration.
- Hosted WS with the entropy resource omitted sends zero upgrade bytes on both attempts in one process. See the [WebSocket handoff](../research/2026-12-06-shared-tls-r1-r3.md#websocket-handoff-for-mcp).
- m68k 68030+68882 with the real contrib curl/OpenSSL archives also refuses two WS attempts with zero upgrade bytes and refuses WSS with zero TLS bytes when entropy.resource is absent.
