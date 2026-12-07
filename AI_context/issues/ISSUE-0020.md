---
id: ISSUE-0020
title: "TLS follow-ups: m68k entropy and latency, connection blocking, provisioning, packaging"
status: backlog
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-07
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
- 2026-12-07: from ISSUE-0027 (closed), recorded here:
  - `ardamcp` on m68k stays plaintext only and unannounced until entropy exists;
  - certificate provisioning on AROS applies to `ardamcp` as to `mcpserver`.
