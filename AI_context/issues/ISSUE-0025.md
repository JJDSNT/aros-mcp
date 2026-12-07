---
id: ISSUE-0025
title: "OpenCode O5.1: follow-up of phase 1 (headless, eras, cancel, clients, m68k, TLS/WSS)"
status: done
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
| Token authentication, direct mode | [ADR 015](../../docs/adr-015.md) accepted and **implemented**: Bearer over TLS on endpoints (`TOKENFILE`, `MCPA_AuthToken`), refused over plaintext without `PLAINAUTH`. Host `test-auth`; the engine against our endpoint 10/10; hosted AROS 21/21, including the engine in direct mode against `mcpserver` |
| Alternative to Basic on the bridge's link | Pairing **implemented** (`PAIR`, `TOKENFILE`): the server password never reaches AROS; a 401 stops the bridge. `pair_check.py` 27/27 (reconnection, expiry, invalidation, refusals); on AROS `mcpattach` paired. Ticket evaluated, not adopted ([note](../research/2026-12-06-opencode-auth.md)) |
| m68k bench method | Staged runs, progress markers, boot apart, early stop; probes `st_*` |
| Crypto duplication in the bridge | Evaluated, alternatives only ([note](../research/2026-12-06-bridge-crypto-duplication.md)) |

Final regressions (2026-12-06, after the ADR 015 implementation, binaries rebuilt):

- **Host:**
  - `make test` rc 0; `test-era` 0 failures;
  - bridge 24/24; O5.1 27/27 under ASan/UBSan and under TSAN;
  - auth evidence 26/26; `test-auth` 29/29; the engine against our endpoint 10/10; pairing
    27/27.
- **Hosted AROS:** ADR 015 21/21; `oc51` 24/24; O3 13/13; app 6/6; app headless 7/7; O4 37/37.
- **m68k:** 6/6 (boot 35 s, script 145 s).

# Limitations remaining (kept explicitly at closure)

These are not resolved by the closure. Each stays recorded here and where it belongs.

- m68k without `entropy.resource`: no WebSocket (refused, loudly).
- Native SMP and a `tc_SpinLock` SDK not run.
- mcp.library endpoints serialise plain tools by default (`max_sync`).
- Legacy `notifications/cancelled` not acted on (ISSUE-0022).
- The engine's routes are experimental upstream; pinned to v2.4.5.
- The patched app builds for x86_64 only.
- Hosted AROS keeps local time: certificates must be backdated on benches.
- The engine leg is WSS only behind a TLS front: the engine itself serves plain HTTP. Over plain
  `http://` the Basic credential (password or session token) travels in clear: lab or trusted
  network only.
- No bridge run on m68k is possible today (no entropy, so no WebSocket key). The m68k entropy,
  the shared TLS and the WebSocket service stay independent fronts (ISSUE-0020,
  `shared-tls-infrastructure.md`, aros-websockets); nothing of them is merged here.
- The 300 s expiry of a pairing code was not run (optional, `PAIR_EXPIRY=1`).
- What the downstream user meant by "token auth" is still unconfirmed; ADR 015 covers the endpoint
  side and the bridge's side.
- One static token per endpoint, rotated by restart; no OAuth. Claude Code and the SDKs not yet
  run against a protected endpoint. The engine logs a refused pairing code (its URL).
- Two TLS stacks in the bridge (evaluated, unchanged).
- curl's init never returns on m68k without entropy (the bridge checks first).

# Closure

**Approved by the maintainer on 2026-12-06**, after the ADR 015 implementation (commits 05c306c to
1c430d6, published). The limitations above remain open and are carried forward: the engine's
experimental routes and m68k into Phase 2 planning (ISSUE-0024); entropy, shared TLS and WebSocket
in their own fronts. Phase 2 does not start until its plan is reviewed.
