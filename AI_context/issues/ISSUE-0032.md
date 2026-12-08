---
id: ISSUE-0032
title: "Initialize the shared HTTP era probe's optional result node"
status: accepted
priority: medium
type: defect
owner: jaime
milestone: none
created_at: 2026-12-08
updated_at: 2026-12-08
blockers: []
depends_on: []
---

Ash's Clang build of `f5a7252` reported a possibly uninitialized `node` in
`ensure()` in `src/net/mcp_call.c`. The caller passes the local by value when
the probe parser produced no node. The ISSUE-0004 era detection change leaves
this path present. Fix independently of ISSUE-0030/0019 under the approved work plan. Cover
non-MCP HTTP replies, invalid JSON-RPC and valid probe answers without
changing era selection or replay behavior. Verify the independent Clang
SDK and existing native and linked HTTP client fixtures.
[Source trace and validation limits](../research/2026-12-08-ash-validation-f5a7252.md)

The maintainer authorized this independent correction and its validation. Report its status at the stage B review.

2026-12-08 implementation evidence: the optional probe node now starts at
`-1`. The HTTP regression exercised a non-JSON 4xx, a wrong response ID,
valid error and DiscoverResult. `make test-era` passed with the existing
fallback and send-count checks under ASan/UBSan and TSAN. The native
GCC builds succeeded on hosted x86_64 and m68k. Ash's independent Clang
SDK and its exact warning command remain to be repeated.

The maintainer accepted the correction on 2026-12-08 within the demonstrated scope. The independent checks recorded above remain pending.
