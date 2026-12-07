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
| m68k | Builds; staged run 6/6 in 116 s: probes, then refuses at start for want of entropy; native endpoint unaffected |
| Token authentication, direct mode | Engine verified to send `Authorization: Bearer` on every request (`auth_check.py`); design in [ADR 015](../../docs/adr-015.md), proposed; **not implemented** |
| Alternative to Basic on the bridge's link | Verified on the engine: pairing session token (as Basic password), single-use ticket; **not implemented** ([note](../research/2026-12-06-opencode-auth.md)) |
| m68k bench method | Staged runs, progress markers, boot apart, early stop; probes `st_*` |
| Crypto duplication in the bridge | Evaluated, alternatives only ([note](../research/2026-12-06-bridge-crypto-duplication.md)) |

Final regressions (2026-12-06, after the last code change):

- **Host:** `make test` rc 0, after the `test_clock` fix; `test-era` 0 failures; bridge 24/24;
  O5.1 27/27 under ASan/UBSan and under TSAN; auth 26/26.
- **Hosted AROS:** `oc51` 24/24; O3 13/13; app 6/6; app headless 7/7; O4 37/37.
- **m68k:** 6/6.

# Limitations remaining

- m68k without `entropy.resource`: no WebSocket (refused, loudly).
- Native SMP and a `tc_SpinLock` SDK not run.
- mcp.library endpoints serialise plain tools by default (`max_sync`).
- Legacy `notifications/cancelled` not acted on (ISSUE-0022).
- The engine's routes are experimental upstream; pinned to v2.4.5.
- The patched app builds for x86_64 only.
- Hosted AROS keeps local time: certificates must be backdated on benches.
- No client authentication on endpoints (ADR 015 proposed); the bridge still uses Basic with
  the server password (pairing proposed).
- Two TLS stacks in the bridge (evaluated, unchanged).
- curl's init never returns on m68k without entropy (the bridge checks first).

# Closure

Awaiting the maintainer's approval.
