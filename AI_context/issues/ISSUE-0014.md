---
id: ISSUE-0014
title: "DNS-SD gaps"
status: ready
priority: medium
type: feature
owner: jaime
milestone: M3
created_at: 2026-11-30
updated_at: 2026-12-05
blockers: []
depends_on: []
---

# Why

Parts of the M3 gate have no evidence.

# What

Interface or address change while published, IPv6 (the responder advertises AAAA but the server listens on IPv4 only), several interfaces, TTL expiry without goodbye.

# Publication and discovery through mcp.library (after L6 of ISSUE-0012)

Recorded at the maintainer's request, 2026-12-05. **Starts after L6**; it is not part of L2 to L6.

Today publication lives in `src/app/mcp_publish.c`, linked into `mcpserver`: a global
`DNSSDBase`, messages printed, the endpoint's plat tick borrowed. The library build refuses
`PUBLISH`. The step is to make publication and discovery a **generic** function of
mcp.library, for any endpoint and any provider:

- **Publication, an endpoint option.** Asked at creation by tag (instance name; off unless
  given), carried out by the endpoint's own process with dnssd.library opened there; its state
  in the endpoint's block, no global, nothing printed. Registered once the loop listens,
  withdrawn on stop and before dispose; retried as now when dnssd.library or mdnsd is absent.
  DNS-SD stays dnssd.library's and mdnsd's (AGENTS.md: do not duplicate DNS-SD).
- **What is advertised**: the draft's TXT keys only (`txtvers`, `proto`, `path`, `proto-ver`),
  nothing about the providers behind the endpoint or the system.
- **Discovery, a client function**: browse and resolve as `mcpdiscover` does, through the
  library, bounded and cancellable as a call (L4), for programs and agents on AROS.
- **Independent of any provider**: nothing in it knows ARDA or any other provider. The ARDA
  provider (ISSUE-0018, P1b) is its **first concrete use**, not its reason.
- **Conditions carried over**: ISSUE-0013 (never plaintext advertised by default; beyond the
  bench only with TLS) and the gaps below (no stale record: address change, IPv6, several
  interfaces, expiry), which this generic function must settle once for every endpoint.

Evidence asked for: an endpoint of the library published and found from AROS and from a host
browser, withdrawn on stop, absent dnssd tolerated, memory balance through publish and
withdraw; hosted, then m68k.

# Validation steps

- [ ] address change
- [ ] IPv6 listener or no AAAA path
- [ ] two interfaces
- [ ] expiry
- [ ] (after L6) publication as an endpoint option of mcp.library, withdrawn on stop
- [ ] (after L6) discovery through the library

# Success / failure criterion

- Success: each case tested hosted.
- Failure: a stale or unreachable endpoint stays advertised.

# Log

- 2026-11-30: created.
- 2026-12-05: ISSUE-0018 (ARDA provider, after L6 of ISSUE-0012) uses publication and discovery of a diagnostic endpoint as an integration scenario that depends on this issue.
- 2026-12-05: generic publication and discovery through mcp.library recorded as a step after L6 of ISSUE-0012; ISSUE-0018 is its first concrete use.
