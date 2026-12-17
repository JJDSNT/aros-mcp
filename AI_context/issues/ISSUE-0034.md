---
id: ISSUE-0034
title: "Evaluate MCP Skills Extension (SEP-2640)"
status: backlog
priority: medium
type: research
owner: jaime
milestone: none
created_at: 2026-12-17
updated_at: 2026-12-17
blockers: []
depends_on: []
---

# Why

Agent Skills can accompany a provider's tools and resources. The approved
SEP-2640 defines an optional protocol binding; its published specification is
Beta, so support must not be presumed stable or mandatory for core MCP.
The modern baseline is 2026-07-28 or later, matching ADR 001.

# What

Evaluate client and server support for `io.modelcontextprotocol/skills`:
capability discovery, the Resources prerequisite, `skills/list` (pagination),
`skills/get`, resource reads, verifiable manifests (including the dynamic
case), and the optional directory listing negotiated by `directoryRead`.
Audit existing Resources support first; do not advertise unsupported methods.
Keep legacy peers and ordinary MCP tools interoperable when the extension is absent.

mcp.library owns wire handling and bounded provider interfaces, not a local
skill registry, model context, activation policy or script execution. A separate
optional adapter can connect the remote catalog to aros-agents, which owns
Agent Skills semantics, progressive loading, user consent and execution.
Preserve independent builds, no mandatory agent/runtime dependency (ADR 007/011).
No new ABI commitments, no change to Express scope or current priorities.

# Validation steps

- [ ] Pin the extension revision, Agent Skills specification, reference SDK and
  conformance scenarios; map normative requirements to current implementation.
- [ ] Evaluate native provider/client fixtures for negotiation, pagination,
  URI validation, manifest limits, reads and error handling; test absence of
  extension, legacy compatibility, cancellation, cleanup and low memory.
- [ ] Evaluate integrity (SHA-256 and size where supplied), provenance,
  origin-scoped access and cache invalidation in the optional host integration.
  Treat remote skill content as untrusted; no implicit local code execution,
  permission elevation or cross-server reads; require explicit per-skill
  approval for host execution.
- [ ] Measure cost and qualify hosted x86_64 and m68k separately under M4;
  pin partner revisions and include failing controls.

# Success / failure criterion

- Success: a scoped design and reproducible interoperability/denial plan with
  requirements mapped, dependencies and footprint assessed, and independent
  builds preserved. Implementation requires a later approved gate.
- Failure: any proposal requiring implicit execution, a mandatory agent
  dependency, unsupported capability advertisement or unbounded resource use.

# References

Reviewed 2026-12-17; pin exact upstream revisions before implementation.

- [SEP-2640](https://github.com/modelcontextprotocol/modelcontextprotocol/blob/main/seps/2640-skills-extension.md)
- [MCP Skills specification (Beta)](https://skills.extensions.modelcontextprotocol.io/specification/beta/skills)
- [Agent Skills specification](https://agentskills.io/specification)
- [Python reference SDK](https://py.sdk.modelcontextprotocol.io/v2/advanced/skills/)
- [Conformance scenarios](https://github.com/modelcontextprotocol/conformance/pull/330)

# Log

- 2026-12-17: recorded for later evaluation; no implementation or conformance claim.
