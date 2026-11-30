---
id: ISSUE-0013
title: "TLS for advertised endpoints"
status: ready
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

- [ ] handshake hosted
- [ ] certificate policy decided
- [ ] memory and time measured

# Success / failure criterion

- Success: a discovered URL works as written.
- Failure: plaintext advertised by default.

# Log

- 2026-11-30: created.
