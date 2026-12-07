---
id: ISSUE-0031
title: "Evaluate OAuth authorization support (no commitment to implement)"
status: backlog
priority: low
type: research
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0004]
---

# Why

The official conformance tool's `auth/*` scenarios fail for our client in both revisions
(ISSUE-0004, [note](../research/2026-12-07-i0004-conformance.md)). Authorization is optional in MCP.
This project implements a static Bearer token per endpoint only
([ADR 015](../../docs/adr-015.md)); the README says full OAuth is not implemented. The maintainer
asked for this issue at ISSUE-0004's close, **for a future evaluation only: no commitment to
implement, and no architectural decision taken here.**

# What an evaluation would look at (none decided)

- **The specification:** what the authorization part of 2025-11-25 and 2026-07-28 requires of a
  client and of a server that choose to support it. The conformance scenarios list it: metadata
  discovery, scopes, token endpoint authentication, pre-registration, client credentials,
  enterprise-managed authorization, DPoP, issuer checks.
- **Who would need it on AROS:** which real servers or clients would require OAuth rather than a
  static token, and for which use.
- **What it would cost:** on the AROS constraints (m68k, no entropy without
  [ISSUE-0020](ISSUE-0020.md), bounded memory, no external runtime); and how it would fit
  mcp.library's provisional ABI ([ISSUE-0030](ISSUE-0030.md)).
- **What ADR 015 already gives,** and whether it is enough.
- **Alternatives,** including not doing it.

# Not now

No implementation until the maintainer opens this front.

# Log

- 2026-12-07: created at the maintainer's request, at the close of ISSUE-0004.
