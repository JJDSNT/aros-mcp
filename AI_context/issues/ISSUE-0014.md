---
id: ISSUE-0014
title: "DNS-SD gaps"
status: ready
priority: medium
type: feature
owner: jaime
milestone: M3
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

Parts of the M3 gate have no evidence.

# What

Interface or address change while published, IPv6 (the responder advertises AAAA but the server listens on IPv4 only), several interfaces, TTL expiry without goodbye.

# Validation steps

- [ ] address change
- [ ] IPv6 listener or no AAAA path
- [ ] two interfaces
- [ ] expiry

# Success / failure criterion

- Success: each case tested hosted.
- Failure: a stale or unreachable endpoint stays advertised.

# Log

- 2026-11-30: created.
- 2026-12-05: ISSUE-0018 (ARDA provider, after L6 of ISSUE-0012) uses publication and discovery of a diagnostic endpoint as an integration scenario that depends on this issue.
