---
id: ISSUE-0035
title: "Evaluate optional MCP Code Mode integration"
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

Code Mode exposes a compact programmable tool interface so generated code can
discover and compose authorized calls without sending every schema or
intermediate result through the model. It is an integration pattern, not a
mandatory MCP wire primitive or a synonym for the Skills extension.
Potential value for small-context local models and constrained targets must be
measured, not assumed.

The existing OpenCode v2.4.5 pilot already observed client-side JavaScript
Code Mode reaching an MCP tool over ordinary `tools/call`, with cancellation
and disconnect behavior recorded in
[the attachment diagnostic](../research/2026-12-06-opencode-attach-step2.md).
That is interoperability evidence, not a native AROS Code Mode implementation.

# What

Compare client/agent-side execution (OpenCode pattern), optional server-side
wrapper or gateway (Cloudflare single tool and search/execute patterns), and
ordinary direct MCP calls as the baseline. Keep mcp.library a protocol library;
reuse catalog, schema, provider, authorization, cancellation and hub contracts.
Place language/runtime and policy in an optional host/provider/adapter, not
the core; coordinate with aros-agents before choosing ownership or a runtime.
Do not require JavaScript, add an interpreter, change the public ABI, or
advertise a new protocol extension by default. No Express scope change.

# Validation steps

- [ ] Pin upstream implementations, licenses and contracts; review the
  existing OpenCode evidence, especially retry/idempotence and cancellation.
- [ ] Compare direct calls and composed read-only workflows for catalog size,
  prompt/result tokens, round trips, latency, peak memory and target footprint.
- [ ] Design a deny-by-default execution boundary; no arbitrary Shell or
  ARexx, implicit filesystem/network access, or credentials in generated code.
  Check enforceable resource/time/output/call limits, authority on each
  mediated call, cancellation, cleanup, partial side effects, and no unsafe
  replay after uncertain delivery. Do not treat AROS task separation as
  proven memory isolation (ADR 008); reject unsafe runtime candidates.
- [ ] Define interoperability/negative fixtures and assess optional host-side
  or remote isolation alternatives if native isolation is insufficient.
  Report hosted x86_64 and m68k qualification separately.

# Success / failure criterion

- Success: measured comparison and an optional design that preserves existing
  MCP contracts and offers an enforceable security boundary within the target
  cost budget, or a justified decision to keep Code Mode external.
- Failure: claiming safety from task separation alone, bypassing per-call
  policy, requiring an external runtime in mcp.library, or claiming native
  support based only on the OpenCode pilot.

# References

Reviewed 2026-12-17; pin specific versions before implementation.
The maintainer explicitly identified Cloudflare's `@cloudflare/codemode` source
package as the architectural reference. Observed package.json version 0.5.10
(MIT) on main; its MCP connector, tool providers, search/describe, execution
and approval contracts are relevant. Evaluate these independently of its
Cloudflare-specific Dynamic Worker executor; no direct port is committed.

- [Cloudflare @cloudflare/codemode source package](https://github.com/cloudflare/agents/tree/main/packages/codemode)
- [Cloudflare Code Mode MCP server guide (experimental)](https://developers.cloudflare.com/agents/model-context-protocol/guides/build-codemode-mcp-server/)
- [MCP community discussion: Code execution with MCP](https://github.com/modelcontextprotocol/modelcontextprotocol/discussions/1780)
- [Existing OpenCode pilot evidence](../research/2026-12-06-opencode-attach-step2.md)

# Log

- 2026-12-17: recorded for later evaluation; no native implementation or runtime selected.
