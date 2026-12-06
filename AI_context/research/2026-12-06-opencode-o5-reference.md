# OpenCode phase 1 completed: the reference implementation (O5)

Date: 2026-12-06. Supersedes parts of [2026-12-06-opencode-o3-o5.md](2026-12-06-opencode-o3-o5.md).
Delivery: [examples/opencode4aros](../../examples/opencode4aros/README.md). Era observability
used for O4: [2026-12-06-era-observability.md](2026-12-06-era-observability.md).

## What the maintainer asked for

The maintainer asked for a public reference implementation in aros-mcp, as part of the acceptance
of O5 and O10, with this content:

- README, Makefile, `server/`, `client/` and `patches/`, including the patch to the port's Zune
  interface;
- reproducible instructions;
- licences respected, no unnecessary duplication, the upstream repository untouched.

On WebSocket the instructions were to reuse the port's `oc_ws` with contrib's libcurl and to write
no alternative; aros-websockets belongs to another effort. On entropy, `arc4random_buf()` is not
to be trusted, and how libcurl gets randomness is to be checked. On architecture: one portable
bridge on plat and the existing worker pool, only the caller differing, and the multi-transport
separation kept.

## The WebSocket: why the first bridge had its own, and why that was withdrawn

The first bridge (`oca_ws`) was written without first stating why `oc_ws` was not reused. The
reason then was that the AROS SDK has no libcurl or OpenSSL. It was not a real obstacle:
`deps.sh` cross-builds contrib's own curl 8.21.0 and OpenSSL 4.0.1 with contrib's patches, as the
port does. `oca_ws` was removed; `oca_link.c` wraps the port's `oc_ws.c` and `oc_sys.c`, compiled
from the pinned source as they are.

Facts that made it work:

- contrib's curl patch provides `Curl_aros_SocketBase` (a bsdsocket base per task), which `oc_ws`
  needs;
- on AROS the port's `oc_aros_tls.c` supplies the pthread keys and the program's `SocketBase`
  without libpthread;
- on the host, the system libcurl 8.5 has no `ws` and no headers, so curl is built against the
  system OpenSSL.

## Entropy

| Path | Source | On failure |
|---|---|---|
| curl's `Curl_rand` (handshake key, ws.c:1281; mask, ws.c:905) | `Curl_ssl_random`, which is OpenSSL's `RAND_bytes` | The error propagates: no key, no frame |
| Contrib's OpenSSL `rand_unix.c` | `getentropy()` | EIO without `entropy.resource`: loud |
| AROS CRT `arc4random_buf()` (upstream 83004d5cc9) | `entropy.resource`, else xorshift128 from time and addresses | **Silent**: the reason `oca_ws` was unsafe on m68k |

No application touches `entropy.resource`. Recorded limits, without reopening the AROSTCP front:

- the quality of the software collector;
- m68k without the resource;
- the engine leg is plaintext anyway.

## Architecture checks

- **One bridge, one implementation.** `oca_bridge.c` runs on plat (`plat_aros.c` or
  `plat_posix.c`) with its worker pool. Only `oca_caller_lib.c` (`mcp.library`) and
  `oca_caller_host.c` (`mcp_run_call`) differ.
- **Layers.** `oca_core` is transport-free: its `refused` event (id, reason busy, effect none,
  generation, slots occupied) is emitted there. `oca_link` is the only transport-aware file.
  `oca_front` is the AROS window glue, shared by `mcpattach` and the patched app.
- **mcp.library has no WebSocket, libcurl or OpenCode code.** Core changes in this phase are
  general:
  - the HTTP query fix (O4);
  - era observability (ADR 014);
  - `mcpserver TEST`, so test tools never appear in a production catalog.
- **Waits are wake-driven.** A host bench run showed the catalog stalling 5 s. `idle()` slept
  its whole interval despite wakes; it was split into `wait_once` (first wake) and `idle`
  (backoff only).
- **TSAN found one race.** The catalog read the worker's result before checking `done`. The result
  is now read only after `done`.

## The patch to OpenCode4Aros v0.8.2

`patches/0001-aros-tools-in-the-status-window.patch`, 215 lines, `opencode.c` only:

- an "AROS tools" section in Status → Overview: a state line, a tools gadget, Attach, Detach, and
  the list of calls;
- the bridge's signal is added to the app's main `Wait`;
- `AROSTOOLS/K` and `AROSLOG/K` for scripts;
- English strings only, not in the catalogs.

It builds with gcc 10.5 (`make port port-aros`). The port's CI uses clang 20.

The port does not retry its first connection: if the engine does not answer yet, it shows its
connect window. The bench waits for the engine (`engine-up`) before starting the app. One bench
run attached to a stale engine left on port 4096 by a diagnostic run; it was found from the
engine log ("port 4096 in use") and killed by PID.

## Results (2026-12-06, engine v2.4.5)

| Bench | Result |
|---|---|
| `test_oca` | 47 checks |
| Host bridge (`make -C examples/opencode4aros check`), ASan/UBSan, then TSAN | 24 passed each |
| Busy instrumentation | 5 calls: 4 taken, 1 refused (id 12, gen 1, occupied 4); the native server saw 4 `sleep start` |
| Hosted AROS O3, `mcpattach` | 13 passed; the window's longest gap 115 ms |
| Hosted AROS, the patched app | 6 passed; screenshot `examples/opencode4aros/img/opencode-app-aros-tools.png` |
| Hosted AROS O4 | 37 passed: auto modern on a dual endpoint (6 modern, 0 legacy) and against `NOLEGACY` |
| `make test` (root) | 14 suites, 0 failures |
| `deps.sh fetch host aros jansson port` into a fresh `OC4A_OUT` | exit 0 |

Sizes, stripped, x86_64: `mcpattach` 4.9 MB, the patched app 6.0 MB. libcurl, OpenSSL and the
port's oc_ws are static.

## Not done or not run

- m68k: neither the port nor contrib's curl was built for it.
- WSS; two clients in one location; a name collision.
- Deterministic bench of a cancel between hand-off and arming.
- Phase 2 (`client/` holds only its scope).
- Client-MCP attachments do not appear in the engine's `GET /api/mcp`, so they are not in the
  app's "MCP servers" list; this matters for O7.
