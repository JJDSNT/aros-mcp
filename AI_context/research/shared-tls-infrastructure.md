# Shared TLS infrastructure — research record

2026-12-06. Research direction, not an accepted upstream design. Central record for aros-mcp, aros-websockets and aros-agents. Avoid independent forks or private ports of the same TLS engine. Different engines may legitimately coexist for compatibility and resource requirements. Prefer improving existing AROS infrastructure; no new TLS repository planned.

## Evidence and inventory

- [T5 report](2026-12-06-tls-t5.md), with links to T1–T4: our experimental mcptls.library uses Mbed TLS 3.6.7 from AROS master Ports, with private server and threading configuration changes. Existing port unchanged; U1–U4 remain upstream candidates.
- Hosted client/server TLS 1.2/1.3, verified hostname/certificate, bounded per-instance arenas, concurrent endpoints, optional loading and expunge tested. T5 end-to-end 9 checks; host TLS 77 checks, zero failures reported. Approximate text size 320 KB m68k, 650 KB x86_64. m68k compilation is not secure runtime validation: entropy unavailable in tested image; measurement-only handshake around 20 seconds. See T5 for full limitations, including abnormal task death, blocking handshake, trust provisioning and no resumption.
- [AmiSSL](https://github.com/jens-maus/amissl): existing shared OpenSSL infrastructure. [AROS x86_64 ABIv11 package](https://arosarchives.os4depot.net/?file=network%2Fmisc%2Famissl-5.x86_64-aros-v11.zip&function=showfile), reported version 5.27. Mainline ABIv1/m68k compatibility and cost not established.
- OpenSSL 1.1.0h in AROS contrib: historical inventory lead; current versions, maintenance and security status require source audit. Not a recommendation to use obsolete OpenSSL.
- [Mbed TLS ABIv11 SDK](https://archives.arosworld.org/?file=development%2Flibrary%2Fmbedtls.x86_64-aros-v11.zip&function=showfile), [arospkg](https://github.com/tomaszstaniak/arospkg): reported Mbed TLS 3.6.7 static client-oriented package with application entropy backend and optional jitterentropy. Verify exact configuration and source differences. Package observations are research leads, not independently built or tested.

## Preferred direction

Evaluate existing shared TLS solutions before choosing a backend. Prefer convergence on the existing AROS Ports Mbed TLS source/build rather than another port, if evidence supports it. Treat mcptls.library as a prototype for reusable native integration, not a permanent MCP-specific TLS engine. Separate protocol-neutral TLS session/I/O, ownership, allocation, deadlines and lifecycle from MCP tags and effect semantics. Investigate shared trust policy, entropy, clock, certificate provisioning and optional loading. No dependency on MCP or Agents for generic TLS. No name (including mbedtls.library), public ABI, packaging location or backend selection is final. No AROSTCP modifications anticipated specifically for TLS.

## Research gates

| Gate | Investigation |
|---|---|
| TLS-R1 | Audit current AROS Ports Mbed TLS revisions, build/configuration, patches, U1–U4 and architecture support |
| TLS-R2 | Compare Tomasz Staniak's SDK and upstream sources; identify convergence opportunities |
| TLS-R3 | Audit AmiSSL/OpenSSL current availability, licenses, ABI compatibility, trust/entropy, footprint and server/client support |
| TLS-R4 | Inventory mcptls.library generic vs MCP-specific code, allocator/threading/CRT adapters, ownership and failure paths |
| TLS-R5 | Compare native shared API alternatives and appropriate AROS/Ports placement; measure hosted/m68k cost, security and lifecycle |
| TLS-R6 | Plan staged migration with existing T1–T5 regressions, independent peers, multi-consumer tests and no downgrade; retire private variant only after parity |

All gates remain research work, not completed audits. Preserve current working MCP TLS and ISSUE-0020 scope. Do not interrupt dual-era work or block OpenCode pilot. Future upstream contributions require technical evidence; no maintainer approval prerequisite for local research. Consumers: [aros-websockets](https://github.com/JJDSNT/aros-websockets), [aros-agents](https://github.com/JJDSNT/aros-agents). No duplicate research records.

## Codex review and execution boundaries (2026-12-06)

Static review supplied by project owner, against MCP 721329d, WS b20daaf and Agents 54b6fda; not independently reproduced here. Inventory update: [contrib OpenSSL recipe](https://github.com/aros-development-team/contrib/blob/master/development/libs/openssl/mmakefile.src) reportedly now 4.0.1, no-shared/no-threads/no-asm; 1.1.0h above is historical only. [AmiSSL 6.2](https://github.com/jens-maus/amissl/releases/tag/6.2) reportedly uses OpenSSL 4.1.1; AROS target declarations do not establish tested ABI/m68k support. [Mainline Mbed TLS recipe](https://github.com/aros-development-team/AROS/blob/be55283/workbench/libs/mbedtls/mmakefile.src) reportedly 3.6.7 client profile with native entropy hooks; compare arospkg SDK and server/threading profiles. Verify revisions, licenses and build results in R1–R3.

Separate three levels: shared source/build recipe first; reusable native integration second; resident shared runtime only after evidence. Prioritize coherent SDK headers and separate server/threading changes. Extract neutral stepwise I/O (WANT_READ/WRITE, pending bytes, handshake/read/write/close) and separate credential/policy profile from live owned session; do not prematurely generalize allocator or global state. Measure reserved versus peak memory (T5 ~580 KB/~56 KB), concurrent independent applications, partial initialization, exhaustion and close order. Audit entropy provenance/readiness on real target; presence and byte count alone are insufficient. Crypto computation may block despite nonblocking I/O. No insecure fallback.

Delegation: Codex may execute TLS-R1–R3 and reproduce T1–T5 in isolated worktrees/builds, then propose R4–R6 based on evidence. No new TLS repository; prefer existing AROS port and separate branches in owner forks, no upstream PR or changes to active MCP code without explicit coordination. No migration or removal of mcptls until parity, independent simultaneous consumers and reviewed update/lifecycle contract. Keep dual-era, OpenCode and Agents E1 independent. Central record remains here; coordinate documentation edits with active MCP work. No gates marked complete by this review.

## Codex evidence update (2026-12-06)

[Audits, isolated reproduction and OpenCode evidence](2026-12-06-shared-tls-r1-r3.md). R1 verified profile/header size differences on both targets. R2 verified identical engine source trees and different profiles. R3 verified contrib 4.0.1, AmiSSL 6.2 release/source boundaries and OpenSSL seed-failure propagation under a hosted getentropy fault injection. Architecture-specific readiness, independent AROS peer repetitions and meaningful comparative residency remain open.
