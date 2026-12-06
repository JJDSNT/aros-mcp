---
id: ISSUE-0025
title: "OpenCode O5.1: follow-up of phase 1 (headless, eras, cancel, clients, m68k, TLS/WSS)"
status: review
priority: high
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0023]
---

# Why

A downstream user's requests after O5 (builds per SDK, headless use, token authentication), and the
items O5 left not run. The maintainer asked for them before Phase 2 (ISSUE-0024), which waits for
approval of this closure.

# What and evidence (2026-12-06)

| Item | Result |
|---|---|
| Builds per SDK: stamp, optional DNS-SD, runtime library | Done, commit 303f5ff ([note](../research/2026-12-06-sdk-builds.md)) |
| Headless: `mcpattach NOGUI`; the app unattended | `ocapphl.script` 7/7: the prompt waits for the attachment, summary `aros tools attached, 1 answered` |
| Native era independent of the engine's | Host and AROS: auto 4/0, modern 3/0, legacy 0/4 (modern/legacy), `NOLEGACY` 4 modern, 5 refused |
| Deterministic cancel before send | Gates at HANDED and ARMED: 4/4 cancelled, effect none, native runs only for the call let go |
| Several clients in one location | Two names: each its own call; a taken name also attaches, a call reaches one |
| WSS on the engine leg | Right CA attaches and calls; wrong CA refused (curl, OpenSSL) |
| TLS on the native leg | Host mbedTLS client, AROS `mcptls.library`: right attaches, wrong refused |
| m68k | Builds; refuses at start for want of entropy, 3/3; native endpoint unaffected |
| Token authentication | Meaning being asked; direct mode: [ADR 015](../../docs/adr-015.md), proposed, not implemented |

Totals: host 27/27 under ASan/UBSan and TSAN; hosted AROS 24/24; regressions bridge 24/24 ×2,
O3 13/13, app 6/6, O4 37/37, `make test` and `test_oca` 47 passed.

# Limitations remaining

- m68k without `entropy.resource`: no WebSocket (refused, loudly).
- Native SMP and a `tc_SpinLock` SDK not run.
- mcp.library endpoints serialise plain tools by default (`max_sync`).
- Legacy `notifications/cancelled` not acted on (ISSUE-0022).
- The engine's routes are experimental upstream; pinned to v2.4.5.
- The patched app builds for x86_64 only.
- Hosted AROS keeps local time: certificates must be backdated on benches.
- No client authentication on endpoints (ADR 015).

# Closure

Awaiting the maintainer's approval.
