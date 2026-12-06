---
id: ISSUE-0013
title: "TLS for advertised endpoints"
status: doing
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
