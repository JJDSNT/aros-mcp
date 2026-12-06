---
id: ISSUE-0013
title: "TLS for advertised endpoints"
status: done
priority: critical
type: feature
owner: jaime
milestone: M3
created_at: 2026-11-30
updated_at: 2026-12-06
blockers: []
depends_on: []
---

# Why

draft-jakab-dawn-agent-discovery-mdns-01 builds an https URL; our server speaks plain HTTP, so a faithful peer cannot connect. Publication is a bench feature until this closes.

# What

Evaluate the mbedTLS port in the AROS tree for server and client; cost on m68k; or a gateway with a protected back end.

# Validation steps

- [x] handshake hosted
- [x] certificate policy decided for T1: the operator's certificate and key, checked to match; clients verify the name (ADR 012, proposed); provisioning on AROS open
- [x] memory and time measured (no low-memory machine)
- [x] client TLS through mcp.library: certificate and name verified, deadline and cancel during the handshake (T4)
- [x] a discovered URL works as written: from the host (T1) and on AROS through the library (T5); m68k not (no entropy, ISSUE-0020)

# Success / failure criterion

- Success: a discovered URL works as written.
- Failure: plaintext advertised by default.

# Log

- 2026-11-30: created.
- 2026-11-30: may advance in parallel (maintainer). Desk audit, upstream 83004d5cc9:
  mbedTLS 3.6.7, TLS 1.2 and 1.3, entropy from entropy.resource. The configuration
  defines `MBEDTLS_SSL_CLI_C` and not `MBEDTLS_SSL_SRV_C`; the built libmbedtls.a of
  the bench SDK has the client handshake steps and no server ones. So the **client**
  can start with what is there, while the **server** needs a change of the AROS
  configuration (upstream, coordinate), a private build, or the gateway.
  `MBEDTLS_THREADING_C` is off: contexts must stay in the owner task. No user of
  mbedtls/ssl.h was found in the tree beyond the port itself.
- 2026-11-30: [evaluation](../research/2026-11-30-tls-evaluation.md). Server and client work on
  hosted AROS against OpenSSL. Treated as a generic AROS matter, four upstream candidates
  (U1 to U4). m68k: no entropy source in the image, seconds per handshake in the
  emulator; the external gateway stays the realistic path for small machines.
- 2026-12-05: ISSUE-0018 (ARDA provider, after L6 of ISSUE-0012) uses publication and discovery of a diagnostic endpoint as an integration scenario that depends on this issue.
- 2026-12-06: **T1 done**: TLS as an optional transport of the loop over a private mbedTLS (server
  handshake, fixed pool), the linked `mcpserver` first; [evidence](../research/2026-12-06-tls.md),
  [ADR 012](../../docs/adr-012.md) (proposed). Host 24 checks against OpenSSL (Python ssl, curl,
  s_client; HTTP/1.1 without ALPN; pool exhausted with connections open; every byte back after
  failed handshakes). **Success criterion met on hosted AROS**: the host's Avahi found the TLS
  endpoint and `https://arosbox.local:8765/mcp` worked as written, certificate verified for the
  announced name; a plaintext endpoint without `PLAIN` is not announced. m68k: TLS refused without
  entropy.resource; with a fixed-seed measurement build about 20 s a handshake in the emulator,
  pool peak 77 KB of 577 KB reserved, the loop blocked meanwhile. Next (T2): TLS in mcp.library
  (shared mbedTLS state: per-task pools and a lock, or one TLS endpoint at a time; a CRT-free
  `mcptls.library`), then client TLS. Not closed: m68k cannot meet the criterion without entropy.
- 2026-12-06: T1 follow-ups (maintainer): the handshake deadline stays absolute from accept (a
  trickling client is dropped at it); at most conns/2 handshakes at once, refusals counted; the
  agreed version and suite recorded. m68k: a request on an established connection waits 24 s while
  another connection handshakes (0.00 s hosted): the blocking computation, now with a number.
- 2026-12-06: **T2**: several TLS endpoints at once ([evidence](../research/2026-12-06-tls-t2.md)).
  Per-instance arenas charged by task and freed by address, mbedTLS's own mutexes
  (`MBEDTLS_THREADING_ALT`: SignalSemaphores on AROS), no lock spanning a handshake, plain
  endpoints taking no TLS lock; the transport no longer sees plat (no circular dependency for a
  `mcptls.library`). Host: three TLS endpoints and a plain one under load, ASan and TSAN (mbedTLS
  instrumented) clean, every arena back to its base, an endpoint made again while the others
  serve. Hosted AROS 8 of 8. m68k A/B, host idle: handshakes +10 to 18 % (allocation cost); abnormal
  removal inside a short locked section blocks other TLS endpoints (ADR 006), stated.
- 2026-12-06: T2 cost located with a microbenchmark on m68k: the registry semaphore around each of
  ~43 000 allocations (+19 %), not the arena (+0 %) nor mbedTLS's mutexes. Fixed with a lock-free
  lookup of the calling task's own arena: +0.7 % in the same benchmark (T1's pool: +2.3 %); the
  full m68k handshake run not repeated. Follow-ups kept open, not tuned now: **handshake latency
  on m68k** (about 20 s) and **connection blocking** (a handshake blocks the other connections of
  its endpoint).
- 2026-12-06: **T3**: TLS through mcp.library ([evidence](../research/2026-12-06-tls-t3.md)): a
  CRT-free `mcptls.library` (no undefined symbol on x86_64 or m68k) opened by mcp.library only for
  an endpoint with `MCPA_TlsCert`; the TLS block in the endpoint's block, the instance per run,
  freed by the endpoint's process. Hosted: refused with a reason without the library; two TLS
  endpoints at once through one mcptls.library, 10 checks each against OpenSSL, 0 failures;
  plaintext through the library 7 of 7 with no mcptls.library present. m68k: loaded, refuses for
  want of entropy. mcp.library +1 080 bytes of text. Next: client TLS. Follow-ups unchanged:
  handshake latency on m68k, connection blocking.
- 2026-12-06: **T4**: client TLS ([evidence](../research/2026-12-06-tls-t4.md)), on the
  mcptls.library infrastructure (T2 and T3 not reopened). Verification always required: the
  authorities from the caller, the name (DNS or IP SAN) always checked, no unverified mode;
  `mcp_call_tls` drives the handshake in the call's select loop under its one deadline and its
  cancel; a refused handshake sends nothing (`MCPR_TLS` with the reason); the client per run, in
  the running task, its block in the call's. Host: 18 checks under ASan and TSAN (our server and
  OpenSSL, TLS 1.3 and 1.2, expired, not yet valid, wrong name, wrong CA, stalled handshake to the
  deadline, cancel during the handshake, plaintext server), arena back to base each call. Hosted
  AROS through mcp.library: 14 + 5 checks, 0 failures, mcptls.library expunged after use (T3
  follow-up done). mcp.library +1 912 bytes of text on m68k. Follow-ups kept: handshake latency on
  m68k (now each TLS call: no resumption), connection blocking, m68k entropy; a cancel waits for a
  computing step; the L5 path with a live client has no test.
- 2026-12-06: **T5, closed** ([evidence](../research/2026-12-06-tls-t5.md)). End to end on AROS,
  both sides through mcp.library: a TLS endpoint discovered on AROS and called at the discovered
  URL with its name verified, a wrong name and a plaintext request refused (9 checks). The whole
  TLS matrix re-run from one build: make test, make test-tls (77 checks, ASan and TSAN),
  tlsaccept (ACCEPTED), tlslib, tlscall, tlse2e, m3lib, call: 0 failures. **The criterion is met
  on hosted AROS** (T1 acceptance, T5 end to end); **not on m68k** (no entropy source). The
  limitations are listed in T5; the deferred work is [ISSUE-0020](ISSUE-0020.md), after the
  dual-era work. Correction: T4's hosted run has 14 AROS checks, not 15.
