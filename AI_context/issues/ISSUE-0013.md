---
id: ISSUE-0013
title: "TLS for advertised endpoints"
status: doing
priority: critical
type: feature
owner: jaime
milestone: M3
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

draft-jakab-dawn-agent-discovery-mdns-01 builds an https URL; our server speaks plain HTTP, so a faithful peer cannot connect. Publication is a bench feature until this closes.

# What

Evaluate the mbedTLS port in the AROS tree for server and client; cost on m68k; or a gateway with a protected back end.

# Validation steps

- [x] handshake hosted
- [ ] certificate policy decided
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
