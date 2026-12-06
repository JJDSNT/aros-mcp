---
id: ISSUE-0023
title: "OpenCode pilot phase 1: AROS as an MCP server for the engine (O1 to O5)"
status: done
priority: high
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0021]
---

# Why

This is the maintainer's recorded priority: practical interoperability with OpenCode4Aros. The
port must not become a dependency, and the core must not be shaped around one application. Plan:
[opencode-interoperability.md](../../docs/opencode-interoperability.md).

# What

- **O1:** the client-MCP contract from the pinned engine v2.4.5, its SDK and the port's sources.
- **O2:** an isolated attachment against the engine binary.
- **O3:** an explicitly selected native tool invoked from the engine through mcp.library over
  loopback, with these conditions:
  - asynchronous, with the Zune window never blocked;
  - the engine's cancel propagated into mcp.library;
  - each call's lifecycle bounded;
  - effects kept distinct, with an unknown effect stated;
  - no automatic replay.
- **O4:** direct Streamable HTTP control.
- **O5:** a small reproducible example with pinned revisions.

# Evidence

Notes: [contract](../research/2026-12-06-opencode-client-mcp-contract.md),
[step 2](../research/2026-12-06-opencode-attach-step2.md),
[O3 to O5](../research/2026-12-06-opencode-o3-o5.md) (superseded in part),
[O5 reference implementation](../research/2026-12-06-opencode-o5-reference.md),
[era observability](../research/2026-12-06-era-observability.md) (ADR 014).

The delivery is the public reference implementation
[examples/opencode4aros](../../examples/opencode4aros/README.md): README, Makefile, `server/`,
`patches/` (the port's Zune app), `client/` (phase 2 scope) and `deps/deps.sh` (pins, nothing
vendored). The WebSocket is the port's own `oc_ws` over contrib's libcurl and OpenSSL. The
earlier `oca_ws` was withdrawn.

| Bench (2026-12-06) | Result |
|---|---|
| `make test` (`test_oca`) | 47 checks |
| `make test-opencode` | 33 checks |
| `make -C examples/opencode4aros check`, under ASan/UBSan and under TSAN | 24 checks each |
| Hosted AROS O3 (`mcpattach`) | 13 checks, the window's longest gap 115 ms |
| Hosted AROS, OpenCode4Aros with `patches/` | 6 checks |
| Hosted AROS O4 | 37 checks; `auto` negotiates modern, shown by the endpoint's era counters and by `NOLEGACY` |

O4 fixed one general bug in the core: a query in the HTTP request target gave 404, and the
engine's `auto` setting fell back to legacy because of it. ADR 014 added era observability to the
core and the library, so that the fallback can be seen on both sides.

# Limitations (kept open elsewhere or stated)

- **Legacy `notifications/cancelled`** is not acted on by the AROS endpoint (ISSUE-0022, now
  with evidence). `auto` is the advice for this engine.
- **Plaintext engine leg.** WSS was not tested; aros-websockets and the TLS work own it. The
  example does not condition on them.
- **Authentication.** Basic only, no tickets.
- **Not run:**
  - m68k (the port and contrib's curl were not built for it);
  - two clients in one location;
  - name collision with the bridge;
  - a deterministic cancel between hand-off and arming.
- **The engine's routes are experimental upstream.** The work is pinned to v2.4.5.
