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
