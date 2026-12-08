---
id: ISSUE-0032
title: "Initialize the shared HTTP era probe's optional result node"
status: open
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
this path present. Fix independently of ISSUE-0030/0019 after review. Cover
non-MCP HTTP replies, invalid JSON-RPC and valid probe answers without
changing era selection or replay behavior. Verify the independent Clang
SDK and existing native and linked HTTP client fixtures.
[Source trace and validation limits](../research/2026-12-08-ash-validation-f5a7252.md)
