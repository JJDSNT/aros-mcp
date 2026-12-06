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
[O3 to O5](../research/2026-12-06-opencode-o3-o5.md). The example is
[examples/opencode](../../examples/opencode/README.md).

| Bench | Result |
|---|---|
| `make test` (`test_oca`) | 59 checks |
| `make test-opencode` | 33 checks |
| `make test-opencode-bridge`, under ASan/UBSan and under TSAN | 22 checks each |
| Hosted AROS O3 | 13 checks, the window's longest gap 105 ms |
| Hosted AROS O4 | 27 checks |

O4 fixed one general bug in the core: a query in the HTTP request target gave 404, and the
engine's `auto` setting fell back to legacy because of it.

# Limitations (kept open elsewhere or stated)

- **Legacy `notifications/cancelled`** is not acted on by the AROS endpoint (ISSUE-0022, now
  with evidence). `auto` is the advice for this engine.
- **Plaintext engine leg.** The WebSocket to the engine is plaintext. `oca_ws` is the pilot's
  own; WSS belongs to aros-websockets and the TLS work.
- **Authentication.** Basic only, no tickets. The password is in `ENV:`.
- **Not run:** m68k (it cross-compiles; fixed memory is about 1.2 MB), two clients in one
  location, and name collision with the bridge.
- **The engine's routes are experimental upstream.** The work is pinned to v2.4.5.
