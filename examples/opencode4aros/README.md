# OpenCode4Aros reference integration

AROS tools for the [OpenCode](https://github.com/anomalyco/opencode) engine, through
[OpenCode4Aros](https://github.com/Ashahell/Opencode4Aros) v0.8.2 and aros-mcp's `mcp.library`.
The engine runs on another machine and calls tools that a native AROS endpoint exposes. An AROS
program opens the connection outbound: nothing dials into AROS.

This is the reference implementation for phase 1 of the OpenCode workstream (O1 to O5,
[ISSUE-0023](../../AI_context/issues/ISSUE-0023.md); plan in
[opencode-interoperability.md](../../docs/opencode-interoperability.md)). It is an example, not
part of `mcp.library`. It defines no public ABI. The engine's routes it uses are experimental
upstream; the work is pinned to engine v2.4.5.

![The OpenCode app on hosted AROS, AROS tools attached from its Status window](img/opencode-app-aros-tools.png)

*The port's own Zune app with [patches/](patches/), on hosted AROS: its Status window attached
`list_volumes` and the engine called it once (`ok, effect done, answered`). Bench `ocapp.script`.*

## Contents

| Path | What |
|---|---|
| [server/](server/) | AROS as an MCP server for the engine: the bridge and its two programs |
| [patches/](patches/) | One patch to the OpenCode4Aros v0.8.2 source: an "AROS tools" section in its Status window |
| [client/](client/) | Phase 2 (O6 to O10): scope only, nothing built yet |
| [deps/deps.sh](deps/deps.sh) | Fetches and builds the pinned dependencies; nothing is vendored |
| [Makefile](Makefile) | Builds, tests and benches |
| [img/](img/) | Screenshots from the hosted AROS benches |

## Architecture

```
 host (or any machine)                         AROS
 ┌──────────────────────┐   WebSocket, Basic   ┌─────────────────────────────────────────────┐
 │ OpenCode engine      │◄─────────────────────┤ the bridge (a process of its own)           │
 │ v2.4.5, client-MCP   │  outbound from AROS  │  oca_link ── the port's oc_ws (libcurl)      │
 │ route, MCP client    │                      │  oca_core ── MCP for the engine, the slots   │
 └──────────────────────┘                      │  oca_bridge ─ plat, the worker pool          │
                                               │  oca_caller_lib ─ mcp.library, one call/slot │
                                               │        │ loopback, Streamable HTTP           │
                                               │        ▼                                     │
                                               │  mcpserver ── mcp.library endpoint           │
                                               │        (list_volumes, ...: chosen tools)     │
                                               │                                              │
                                               │  front end: mcpattach (own Zune window) or   │
                                               │  the OpenCode app's Status window (patched), │
                                               │  through oca_front: a ring and one signal    │
                                               └─────────────────────────────────────────────┘
```

The engine is the MCP client. On its client-MCP route
(`/api/experimental/client-mcp?name=&location[directory]=`) it sends `initialize`, `tools/list`
and `tools/call` and expects the answers. The bridge answers them by calling the native endpoint
through `mcp.library`.

### Layers

The bridge keeps the concerns apart. Each layer knows only the one below it:

| Layer | File | Knows |
|---|---|---|
| MCP semantics for the engine | `oca_core.[ch]` | Messages as text. The catalog frozen from the native endpoint, OCA_SLOTS slots, the generation of the connection, outcomes and effects, BUSY. No I/O, no transport, no OpenCode specifics beyond the route's protocol. Unit-tested on the host (`test_oca`, 47 checks). |
| Lifecycle and concurrency | `oca_bridge.[ch]` | The plat layer (`src/net/plat_*.c`) and its bounded worker pool, one worker per slot. Waits only on plat_select, woken by a completion, a link event or a command; no polling. One implementation for AROS and the host. |
| Execution of a call | `oca_caller_lib.c` (AROS), `oca_caller_host.c` (host) | The only part that differs: `mcp.library`'s call (one per worker, cancel through the library) or the core's `mcp_run_call` on the host. Both report the same effect decision. |
| Transport adapter | `oca_link.[ch]` | The engine's WebSocket through the port's own `oc_ws`. The only file that knows the transport. |
| Program front ends | `oca_front.[ch]`, `mcpattach.c`, `ocabridge.c`, the patch | Starting the bridge, showing its events, commands. |

Nothing of this is in `mcp.library`: no WebSocket, no libcurl, no OpenCode dependency in its core.
The bridge is an ordinary client of the library's call interface, as any other program. The core
changes this work caused are general:

- the HTTP query-path fix (O4);
- the era observability of [ADR 014](../../docs/adr-014.md);
- the `TEST` switch of `mcpserver`.

### Guarantees and where they are tested

| Guarantee | How | Evidence |
|---|---|---|
| Bounded pool | OCA_SLOTS (4) workers, made once; a fifth call is refused with -32003 BUSY, effect none, never queued | Host bench: 4 taken, 1 refused, **4** `sleep start` lines at the native server for 5 calls |
| Structured refusal | Event `refused`: call id, reason `busy`, effect `none`, connection generation, slots occupied. Emitted by `oca_core` (transport-free) | `test_oca`; host bench checks every field; the Zune list shows "refused, busy (4 running), nothing sent" |
| Completion wakes the loop | A worker ends with `wake_owner`; the net task sleeps in `plat_select(-1)` | TSAN-clean host bench; the window's longest gap on AROS 115 ms over 165 ticks of 100 ms |
| Cancel reaches running calls | The engine's `notifications/cancelled` or the window: `plat_stop` / the library's cancel on that slot's call | Host and AROS benches: effect `unknown`, nothing answered after the cancel |
| Cancel of a call not yet begun | A worker checks `cancel` under the lock before arming: CANCELLED, effect none, nothing sent | Code path (`oca_bridge.c`, `worker`); the interval is too short to bench deterministically |
| Disconnect invalidates replies | Each connection has a generation; a completion of an older one is `undeliverable` and never sent | Host and AROS benches: "lost call" not replayed, counter `undeliverable` |
| Ownership of buffers | Each worker owns its argument and answer buffers; the core reads them only once the worker is done; a link message stays the link's until the next call | ASan/UBSan and TSAN host benches (a TSAN report on the catalog read was fixed: the result is read only after `done`) |
| Effects NONE / UNKNOWN / DONE | From the caller: none when nothing was sent, done when the server answered, unknown otherwise | Host bench: native errors answered with effect done, cancels unknown, refusals none |
| No automatic replay | Nothing is sent twice: a lost call ends as `undeliverable` | Benches above |
| Slow test tools not in production catalogs | `mcpserver` registers `test_*` only with `TEST`; `EXPOSE test_sleep` without it fails | `ocapp.script`: refused at start; the app's catalog has 1 tool, no `test_sleep` |

## The WebSocket adapter: experimental

The bridge does not implement WebSocket. `oca_link` uses the port's own `oc_ws.c` and `oc_sys.c`,
compiled from the port's pinned source as they are: libcurl 8.21's WebSocket (`CONNECT_ONLY` 2)
on a task of its own, bounded queues, a notify callback. libcurl is AROS contrib's, built with the
port's own configure options plus `--enable-websockets` (see Dependencies).

Limitations:

- **Plaintext only so far.** The engine leg runs over `http://`, with the password in Basic
  authentication. `wss://` would work through libcurl and OpenSSL, but it is not tested here, and
  the engine binds where you tell it. Use it only on a host-only or trusted network. WSS and a
  shared WebSocket service belong to [aros-websockets](https://github.com/JJDSNT/aros-websockets)
  and the TLS work; this example does not condition on them.
- **The route is experimental upstream** (`/api/experimental/client-mcp`). It speaks the legacy
  MCP era (2025-11-25). The bridge pins it and checks it against engine v2.4.5 only.
- **Authentication:** Basic only, no tickets. `mcpattach` reads the password from `PASSWORD` or
  `ENV:OPENCODE_PASSWORD`; the patched app uses the password it connected with.
- **Size.** libcurl, OpenSSL and the port's oc_ws are linked statically: `mcpattach` is 4.9 MB
  stripped, the patched app 6.0 MB stripped (x86_64). The app links them already, so the bridge
  adds little to it. A shared WebSocket service would remove the copy from `mcpattach`.
- **m68k not built.** The port and contrib's curl/OpenSSL target x86_64 here.
- **One client per location.** Two bridges with the same name in the same directory were not
  tested; the engine keys attachments by name and location.

### Entropy

The WebSocket handshake key and every frame mask come from libcurl's `Curl_rand`. With OpenSSL,
that is `RAND_bytes`, and errors propagate: no key, no handshake; no mask, no frame. Contrib's
OpenSSL patch seeds `RAND_bytes` from the C library's `getentropy()`. On AROS, `getentropy()`
returns EIO when `entropy.resource` cannot give entropy: a loud failure, not a weak key.

The bridge does not call `arc4random_buf()`. That one falls back silently to a weak generator
seeded from time and addresses when `entropy.resource` is missing (AROS CRT, upstream 83004d5cc9).
This was a reason to drop the bridge's own earlier WebSocket client, which used it.

Neither the bridge nor the app touches `entropy.resource`: applications go through the C library,
which owns it. Limitations, recorded rather than reopened here:

- the quality of the software collector behind `entropy.resource`;
- m68k systems without it.

Masks protect intermediaries, not secrecy. The engine leg is plaintext regardless.

## Dependencies and versions

Every input is pinned by sha256 and fetched from its origin by [deps/deps.sh](deps/deps.sh):

| Input | Version | Licence | Used for |
|---|---|---|---|
| OpenCode engine | v2.4.5, `opencode-linux-x64.tar.gz` sha256 `51a439e5…40fdff` | MIT | The benches (host only) |
| OpenCode4Aros source | v0.8.2, `OpenCode-0.8.2-src.tar.gz` sha256 `b8c960ab…7b2eeb` | MIT | `oc_ws.c`, `oc_sys.c`, `oc_aros_tls.c` as they are; the app, patched |
| curl | 8.21.0, sha256 `aa1b66a7…c72e6` (GPG: Daniel Stenberg, 27ED EAF2 2F3A BCEB 50DB 9A12 5CC9 08FD B71E 12C2) | curl (MIT-like) | WebSocket and HTTP, static |
| OpenSSL | 4.0.1, sha256 `2db3f3a0…7dd09` | Apache-2.0 | libcurl's TLS and `Curl_rand`, static |
| AROS contrib patches | commit `5783e056d45e3c8ba0409b551c56667098c58b07`: `curl-8.21.0-aros.diff`, `openssl-4.0.1-aros.diff` | as contrib | `Curl_aros_SocketBase`, the AROS ports |
| jansson | 2.14.1, sha256 `2521cd51…e2b3` (GPG: Petri Lehtinen, B5D6 953E 6D50 59ED 7ADA 0F2F D365 7D24 D058 434C) | MIT | Only the patched app |
| AROS toolchain | x86_64 cross gcc 10.5 (`x86_64-aros-gcc`) and an SDK of the same master | AROS | AROS builds |

curl's configure options are those of the port's `ci/build-deps.sh`, with `--enable-websockets`.
`deps.sh` refuses a curl without WebSockets or without OpenSSL. On the host, curl is built against
the system OpenSSL: the system's libcurl 8.5 has neither `ws` nor headers. Nothing of the port is
copied into this tree. The port's MIT notice stays with its source in `build/oc4a/port`, and the
patch only adds lines.

## Build

From the aros-mcp root, or with `make -C examples/opencode4aros`. Everything goes under
`build/oc4a`.

```sh
# host: libcurl (WebSockets, system OpenSSL) and the port's source; the bridge with ASan/UBSan and TSAN
make -C examples/opencode4aros deps-host host test

# AROS x86_64: AROS_CC is the cross gcc, AROS_SDK the matching .../AROS/Developer
export AROS_CC=.../x86_64-aros-gcc AROS_SDK=.../AROS/Developer
make -C examples/opencode4aros deps-aros          # OpenSSL, libcurl, jansson for AROS; the port's source
sh tools/build-aros.sh build/aros-x64             # mcp.library and mcpserver of this tree
make -C examples/opencode4aros aros               # mcpattach
make -C examples/opencode4aros port port-aros     # the port, patched, and the patched OpenCode app
```

Outputs: `build/oc4a/out/{ocabridge,ocabridge_tsan.sh,test_oca}` on the host,
`build/oc4a/out/aros-x86_64/{mcpattach,OpenCode}` for AROS. `deps.sh` was run clean into a fresh
directory on 2026-12-06 (`OC4A_OUT=build/oc4a-repro`, exit 0). The AROS builds used the gcc 10.5
crosstools of a master build, with the mcpmaster hosted SDK. The port's own CI uses clang 20 and a
frozen SDK. The app built with gcc too, with `-Wno-format-truncation` for the port's files only.

## Configure and run

On the engine's machine, with a password (`OPENCODE_SERVER_PASSWORD`) and an address AROS can
reach:

```sh
OPENCODE_SERVER_PASSWORD=secret opencode serve --hostname 192.168.166.1 --port 4096
```

On AROS, the native endpoint first. It is loopback only, and only the tools you name are exposed:

```
mcpserver EXPOSE list_volumes
```

Then either front end.

- **The OpenCode app, patched.** Connect to the engine as usual. Then open Status → Overview →
  "AROS tools", name the tools (comma-separated) and press Attach. Detach takes them away. From a
  script:
  `OpenCode URL http://192.168.166.1:4096 PASSWORD secret AROSTOOLS list_volumes AROSLOG T:aros.log`.
- **mcpattach, standalone.** `mcpattach ENGINE http://192.168.166.1:4096 TOOLS list_volumes`.
  The password is `PASSWORD`, or else `ENV:OPENCODE_PASSWORD`. Its window shows the state, the
  catalog and each call; it can cancel the selected call, reconnect and quit. Other arguments:
  `NAME` (default `aros`), `DIR`, `NATIVE`/`NPORT` (default 127.0.0.1:8765), `ERA`, `TIMEOUT`,
  `LOG`, `CMD`, `SECONDS` and `NOGUI`; see the header of `server/mcpattach.c`.

![mcpattach on hosted AROS during a call](img/mcpattach.png)

The engine then offers the tools to its model as `tools.<name>.<tool>`.

## Benches

All of them need the engine binary: `OPENCODE=path/to/opencode` (v2.4.5).

| Bench | Command | Result (2026-12-06) |
|---|---|---|
| Unit: `oca_core` | `make -C examples/opencode4aros test` (also in the root `make test`) | 47 checks, 0 failures |
| Host bridge, ASan/UBSan, then TSAN | `make -C examples/opencode4aros check OPENCODE=...` | 24 passed, 0 failed, each |
| Hosted AROS O3: `mcpattach` | `tests/aros/ocae2e.script` + `tests/opencode/run_aros_host.sh` | 13 passed; the window's longest gap 115 ms |
| Hosted AROS: the patched app | `tests/aros/ocapp.script` + `CHECK=app_check.py run_aros_host.sh` | 6 passed |
| Hosted AROS O4: the engine's own client, no bridge | `tests/aros/ocdirect.script` + `tests/opencode/run_direct_host.sh` | 37 passed |
| Era observability (host) | `make test-era` | 166 PASS, ASan and TSAN |

How to run the hosted ones is in [docs/test-benches.md](../../docs/test-benches.md). O4 shows the
engine's `auto` setting negotiating the modern era in two independent ways:

- against a modern-only endpoint (`NOLEGACY`), where a fallback to legacy could not work, it
  connects and gets answers;
- on a dual-era endpoint, where legacy was possible, the endpoint's own counters show 6 modern
  requests and **0** legacy.

The `legacy` setting is refused by the modern-only endpoint (-32020) and counted as a version
refusal there.

Not run: m68k, two clients in one location, the bridge's name colliding with a configured server,
WSS.

## Licence

The files here are aros-mcp's (see the repository). The port's files are compiled from its pinned
release under its MIT licence. The patch is a derivative of the port's `opencode.c` and is offered
under the same MIT terms.
