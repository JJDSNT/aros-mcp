# OpenCode4Aros reference integration

AROS tools for the [OpenCode](https://github.com/anomalyco/opencode) engine, through
[OpenCode4Aros](https://github.com/Ashahell/Opencode4Aros) v1.0.0 and aros-mcp's `mcp.library`.
The engine runs on another machine and calls tools that a native AROS endpoint exposes. An AROS
program opens the connection outbound: nothing dials into AROS.

This is the reference implementation for phase 1 of the OpenCode workstream (O1 to O5,
[ISSUE-0023](../../AI_context/issues/ISSUE-0023.md), and the O5.1 follow-up,
[ISSUE-0025](../../AI_context/issues/ISSUE-0025.md); plan in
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
| [patches/](patches/) | Patches to the OpenCode4Aros v1.0.0 source, applied in order (`patch -p1` or `git apply`): 0001 an "AROS tools" section in its Status window; 0002 one "MCP servers" list (phase 2, O7); 0003 servers managed on the engine (O8(a)); 0004 servers bridged by the app, several at once (O8(b), O9); 0005 their strings in the app's catalog, with German and Dutch entries awaiting a native speaker's review; 0006 a Brazilian Portuguese catalog, `portuguese-brazil` as AROS names the language (ISSUE-0029) |
| [client/](client/) | Phase 2 (O6 to O10, done 2026-12-07): scope; O7's list is in patch 0002 over the generic `src/core/mcp_srvlist` |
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
| Cancel of a call not yet begun | A worker checks `cancel` under the lock before arming; a cancel after arming reaches the caller before it sends: CANCELLED, effect none, nothing sent | Deterministic (O5.1): a bench-only gate (`test_gate`, `OCA_TEST_GATE` / `GATE`) holds the worker at each of the two points (taken, armed) until the cancel was taken, by the engine and on AROS; host and AROS: 4/4 cancelled, effect none; the AROS endpoint counted `test_sleep runs 1` (only the call let go) |
| Disconnect invalidates replies | Each connection has a generation; a completion of an older one is `undeliverable` and never sent | Host and AROS benches: "lost call" not replayed, counter `undeliverable` |
| Ownership of buffers | Each worker owns its argument and answer buffers; the core reads them only once the worker is done; a link message stays the link's until the next call | ASan/UBSan and TSAN host benches (a TSAN report on the catalog read was fixed: the result is read only after `done`) |
| Effects NONE / UNKNOWN / DONE | From the caller: none when nothing was sent, done when the server answered, unknown otherwise | Host bench: native errors answered with effect done, cancels unknown, refusals none |
| No automatic replay | Nothing is sent twice: a lost call ends as `undeliverable` | Benches above |
| Slow test tools not in production catalogs | `mcpserver` registers `test_*` only with `TEST`; `EXPOSE test_sleep` without it fails | `ocapp.script`: refused at start; the app's catalog has 1 tool, no `test_sleep` |
| Native era independent of the engine's | The engine leg is the route's (legacy); the native leg is `ERA` / `OCA_ERA` (auto, modern, legacy) | O5.1, host and AROS: one dual endpoint per native era, read from its era counters (auto and modern served modern only, legacy legacy only); same answer to the engine; a `NOLEGACY` endpoint serves auto and refuses legacy for its version |
| Several clients in one location | Attachments are keyed by name and location | O5.1: two bridges under different names called from one script, each took only its own call; host: a third under a taken name attached too, and a call reached exactly one of them |
| No silent weak randomness, no hang | `oca_link_global` asks OpenSSL for random bytes first and refuses with the reason | O5.1, m68k (no `entropy.resource`): `mcpattach` refuses at start ("no entropy source"); without the check libcurl's global init never returned there |

## The WebSocket adapter: experimental

The bridge does not implement WebSocket. `oca_link` uses the port's own `oc_ws.c` and `oc_sys.c`,
compiled from the port's pinned source as they are: libcurl 8.21's WebSocket (`CONNECT_ONLY` 2)
on a task of its own, bounded queues, a notify callback. libcurl is AROS contrib's, built with the
port's own configure options plus `--enable-websockets` (see Dependencies).

Limitations:

- **WSS works, plaintext is still the default.** The engine serves plain HTTP only. Behind a TLS
  front, `mcpattach ENGINE https://... ENGINECA file` (host: `OCA_ENGINE_CA`) gives `wss://`, curl
  verifying the certificate with OpenSSL. Tested on the host and on hosted AROS: a call answered, and
  a wrong authority refused ("self-signed certificate"). Over `http://` the password travels in
  Basic authentication: use that only on a host-only or trusted network. A shared WebSocket service
  belongs to [aros-websockets](https://github.com/JJDSNT/aros-websockets).
- **The route is experimental upstream** (`/api/experimental/client-mcp`). It speaks the legacy
  MCP era (2025-11-25). The bridge pins it and checks it against engine v2.4.5 only.
- **Authentication to the engine ([ADR 015](../../docs/adr-015.md)):** Basic, with one of two
  secrets:
  - **pairing** (`mcpattach PAIR code TOKENFILE file`; host `OCA_PAIR`, `OCA_TOKEN_FILE`). Someone
    with the password runs `opencode pair` (or `POST /api/pair`) on the engine's side. The bridge
    redeems the code once for the engine's session token, keeps it in `TOKENFILE` (owner-only) and
    uses it as the Basic password from then on. The server password never reaches AROS.
    - The token lasts 30 days. It survives an engine restart with the same password and is revoked
      by a new password.
    - A 401 stops the bridge: "pair again"; there is no retry loop.
    - The code travels in the engine's URL path by its design: single use, 300 s. The engine logs
      a refused code.
  - **the server password** (`PASSWORD`, else `ENV:OPENCODE_PASSWORD`). `PASSWORD` cannot be given
    together with `PAIR` or `TOKENFILE`. The patched app uses the password it connected with.

  The client-MCP single-use ticket was evaluated and not adopted (the
  [note](../../AI_context/research/2026-12-06-opencode-auth.md) explains why). No credential is
  shown or logged by the bridge.
- **Native endpoint protected by a token:** `NATIVETOKEN file` (host `OCA_NATIVE_TOKEN_FILE`) for
  an endpoint started with `TOKENFILE`, normally together with `NATIVECA`. A refusal stops the
  bridge. Two refusals happen before anything reaches the endpoint, so its refused count stays
  0 for them:
  - **a token of the wrong form:** `mcp.library` accepts 16 to 256 characters of
    `A-Za-z0-9-._~+/`, with `=` only at the end. The bridge stops at once with "no native call
    can be made: invalid token ...";
  - **a certificate that fails verification** (a wrong `NATIVECA`, a wrong `NATIVENAME`, an
    expired certificate): the bridge stops at the first listing, with mbedTLS's reason.

  A handshake that fails without a verification result (not a TLS server, the network) is
  retried with backoff, and its note names the reason.
- **Exit status of `mcpattach`:**
  - 0 for an ordinary end: quit, Ctrl-C or `SECONDS`;
  - 10 (`RETURN_ERROR`) when the bridge stopped by itself for good: the engine's 401, the engine
    link not opened, the native endpoint's 401, no native call possible, a certificate refused;
  - 20 (`RETURN_FAIL`) when it could not start.
- **Two TLS stacks.** curl/OpenSSL for the engine, `mcptls.library` for a TLS native endpoint. On
  m68k curl and OpenSSL are 3.9 MB of the 3.94 MB loaded. Alternatives, from curl over mbedTLS to
  a shared WebSocket service, are evaluated in
  [bridge-crypto-duplication](../../AI_context/research/2026-12-06-bridge-crypto-duplication.md);
  nothing is changed yet.
- **Size.** libcurl, OpenSSL and the port's oc_ws are linked statically: `mcpattach` is 4.9 MB
  stripped, the patched app 6.0 MB stripped (x86_64). The app links them already, so the bridge
  adds little to it. A shared WebSocket service would remove the copy from `mcpattach`.
- **m68k: builds, refuses.** `deps.sh aros` with `AROS_ARCH=m68k` and `make aros AROS_ARCH=m68k`
  build contrib's OpenSSL and curl and `mcpattach` (6.5 MB) for m68k. The emulated 68030 has no
  `entropy.resource`, so OpenSSL has no random bytes, and `mcpattach` refuses at start with that
  reason. The staged probes showed `curl_global_init` never returning there, with or without a
  `RAND_bytes` first. The patched app was not built for m68k.
- **Names.** Attachments are keyed by name and location: give each bridge its own `NAME`. Two
  attachments under one name were both accepted by the engine; which one a call reaches is the
  engine's choice, so avoid it.

### Entropy

The WebSocket handshake key and every frame mask come from libcurl's `Curl_rand`. With OpenSSL,
that is `RAND_bytes`, and errors propagate: no key, no handshake; no mask, no frame. Contrib's
OpenSSL patch seeds `RAND_bytes` from the C library's `getentropy()`. On AROS, `getentropy()`
returns EIO when `entropy.resource` cannot give entropy: a loud failure, not a weak key.

The bridge does not call `arc4random_buf()`. That one falls back silently to a weak generator
seeded from time and addresses when `entropy.resource` is missing (AROS CRT, upstream 83004d5cc9).
This was a reason to drop the bridge's own earlier WebSocket client, which used it.

Neither the bridge nor the app touches `entropy.resource`: applications go through the C library,
which owns it. Before libcurl starts, `oca_link_global` asks OpenSSL for 16 random bytes and refuses
when there are none (O5.1). On m68k without `entropy.resource`, `RAND_bytes` fails loudly ("entropy
source strength too weak"), while `curl_global_init()` was seen never to return
(`tests/aros/ocinit.c` shows each step). Limitations, recorded rather than reopened here:

- the quality of the software collector behind `entropy.resource`;
- m68k systems without it (the bridge refuses there; the patched app would meet the hang in its own
  libcurl init).

Masks protect intermediaries, not secrecy. The engine leg is plaintext regardless.

## Dependencies and versions

Every input is pinned by sha256 and fetched from its origin by [deps/deps.sh](deps/deps.sh):

| Input | Version | Licence | Used for |
|---|---|---|---|
| OpenCode engine | v2.4.5, `opencode-linux-x64.tar.gz` sha256 `51a439e5…40fdff` | MIT | The benches (host only) |
| OpenCode4Aros source | v1.0.0, `OpenCode-1.0.0-src.tar.gz` sha256 `777535d9…8e1ede7` (v0.8.2 until 2026-12-07) | MIT | `oc_ws.c`, `oc_sys.c`, `oc_aros_tls.c`, `oc_aros_crash.c` as they are; the app, patched; its catalogs made by the port's `tools/catcomp.py` |
| curl | 8.21.0, sha256 `aa1b66a7…c72e6` (GPG: Daniel Stenberg, 27ED EAF2 2F3A BCEB 50DB 9A12 5CC9 08FD B71E 12C2) | curl (MIT-like) | WebSocket and HTTP, static |
| OpenSSL | 4.0.1, sha256 `2db3f3a0…7dd09` | Apache-2.0 | libcurl's TLS and `Curl_rand`, static |
| AROS contrib patches | commit `5783e056d45e3c8ba0409b551c56667098c58b07`: `curl-8.21.0-aros.diff`, `openssl-4.0.1-aros.diff` | as contrib | `Curl_aros_SocketBase`, the AROS ports |
| jansson | 2.14.1, sha256 `2521cd51…e2b3` (GPG: Petri Lehtinen, B5D6 953E 6D50 59ED 7ADA 0F2F D365 7D24 D058 434C) | MIT | Only the patched app |
| AROS toolchain | x86_64 cross gcc 10.5 (`x86_64-aros-gcc`) and an SDK of the same master; m68k: the b35 gcc 6.5 and the mcpmaster m68k SDK | AROS | AROS builds |
| aros-mcp's mbedTLS build | the root Makefile's `build/mbed-host` (from the AROS tree's mbedTLS sources) | Apache-2.0 | The host bridge's TLS to the native endpoint (`OCA_NATIVE_CA`), as `mcptls.library` on AROS |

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

# m68k (builds; refuses to run without entropy.resource, see Entropy)
AROS_ARCH=m68k AROS_CC=.../m68k-aros-gcc AROS_SDK=.../amiga-m68k/AROS/Developer \
  sh examples/opencode4aros/deps/deps.sh aros && make -C examples/opencode4aros aros AROS_ARCH=m68k
```

`mcpattach` and `mcp.library` carry the SDK they were built for in `$VER` (`Version FILE FULL`).

Outputs: `build/oc4a/out/{ocabridge,ocabridge_tsan.sh,test_oca}` on the host,
`build/oc4a/out/aros-x86_64/{mcpattach,OpenCode,Catalogs/<language>/OpenCode.catalog}` for AROS. `deps.sh` was run clean into a fresh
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
  `LOG`, `CMD`, `SECONDS` and `NOGUI` (headless); `ENGINECA` (a `wss://` engine behind TLS),
  `NATIVECA`/`NATIVENAME` (a TLS native endpoint, verified through `mcptls.library`), and `GATE`
  (benches only); see the header of `server/mcpattach.c`.
- **Unattended.** The patched app with `SECS` and `PROMPT` as well sends its prompt only once the
  AROS tools are attached, then prints a summary line with `aros tools attached, N answered`, and
  fails when none was answered (`ocapphl.script`).

- **The "MCP servers" list (phase 2, O7, patch 0002).** Status → Overview lists, in one list:
  - the servers the engine knows;
  - those AROS discovers by DNS-SD (https, by the draft; nothing found is contacted);
  - the app's own bridge attachment.

  The columns are Source (Engine, DNS-SD, Bridge), Name, State (Available, Connected,
  Disconnected, Error), Access (Direct, Bridge, or `-` when not known) and URL. Each source and
  state has an image beside its word.
  - Rows merge only when they are one endpoint by URL. The engine gives no URLs for its servers
    (v2.4.5), so its rows stand apart, and a name used by two rows marks both `[name clash]`.
  - Connect and Disconnect act on engine rows only.
  - `NODISCOVER` turns discovery off. `SERVERSLOG file` logs the list (benches).

![The "MCP servers" list: DNS-SD, Bridge and Engine rows, a name clash](img/o7-mcp-servers.png)

- **Managing servers on the engine (O8(a), patch 0003).** Under the list:
  - Name, URL and Token file, then Add. Picking a discovered row fills Name and URL. Add puts the
    server on the engine, which dials it (direct).
  - Remove takes away one the app added.
  - The token file is named by path; the token is read only to make the request, and never shown
    or saved.
  - The list is kept in `ENV:OpenCode4Aros/mcp-servers` and `ENVARC:` without secrets, and
    re-applied when the engine restarts. A server in error is not retried.
  - Plaintext `http://` only when typed by hand (lab).

![Managed servers: AROS-O8 merged with its announcement, lab in error](img/o8a-mcp-servers.png)

ARDA's read-only diagnostics, added by hand as a lab entry (`arda`, `http://…:8780/mcp`), and a
call to `arda_sysinfo` made by the engine:

![ARDA connected in the list](img/o8a-arda-servers.png)
![The arda_sysinfo call in the transcript](img/o8a-arda-call.png)

- **Bridged servers (O8(b) and O9, patch 0004).** A managed server whose Access is Bridge is not
  given to the engine:
  - the app's remote bridge reaches it through mcp.library and offers its tools to the engine
    under its name. The bridge is `server/oca_mfront.c`, which runs `oca_multi` on the generic
    `src/net/mcp_hub`;
  - this is the path for what only AROS reaches, or a TLS server verified with a CA held on AROS
    (`BRIDGECA file`);
  - several servers at once, each with its own token and state; a refused or unreachable server
    affects only itself.
- **The Token file field** has the standard file button. It opens the native ASL requester, and
  the path picked fills the field, which stays editable.

![Bridged servers: arda and aros connected, wrong in error](img/o8b-bridged-servers.png)
![The token file picked with the ASL requester](img/o8b-token-asl.png)

![mcpattach on hosted AROS during a call](img/mcpattach.png)

The engine then offers the tools to its model as `tools.<name>.<tool>`.

## Benches

All of them need the engine binary: `OPENCODE=path/to/opencode` (v2.4.5).

| Bench | Command | Result (2026-12-06) |
|---|---|---|
| Unit: `oca_core` | `make -C examples/opencode4aros test` (also in the root `make test`) | 47 checks, 0 failures |
| Host bridge, ASan/UBSan, then TSAN | `make -C examples/opencode4aros check OPENCODE=...` | 24 passed, 0 failed, each |
| Host O5.1: eras, clients, deterministic cancel, WSS, native TLS; ASan/UBSan, then TSAN | `CHECK=o51_check.py POSIX_SERVER=... POSIX_SERVER_TLS=... tests/opencode/run_bridge.sh ...` | 27 passed, 0 failed, each |
| Hosted AROS O3: `mcpattach` | `tests/aros/ocae2e.script` + `tests/opencode/run_aros_host.sh` | 13 passed; the window's longest gap 105 to 135 ms |
| Hosted AROS: the patched app | `tests/aros/ocapp.script` + `CHECK=app_check.py run_aros_host.sh` | 6 passed |
| Hosted AROS: the patched app unattended | `tests/aros/ocapphl.script` + `CHECK=app_headless_check.py` | 7 passed |
| Hosted AROS O5.1: the same as on the host, through mcp.library, 12 bridges | `tests/aros/oc51.script` + `CHECK=aros51_check.py CERTS=...` | 24 passed |
| Host O9: four remote servers at once through `ocamulti`, ASan/UBSan then TSAN | `make -C examples/opencode4aros check-multi OPENCODE=/abs/path` | 24 passed, 0 failed, each |
| Hosted AROS O8(b): four bridged servers on AROS's loopback, TLS and tokens, an engine restart | `tests/aros/ocapp8b.script` + `CHECK=app_bridge_check.py CERTS=...` | 18 passed |
| Hosted AROS O4: the engine's own client, no bridge | `tests/aros/ocdirect.script` + `tests/opencode/run_direct_host.sh` | 37 passed |
| Emulated m68k (68030), staged | `tests/aros/ocm68k.script` + `CHECK=m68k_check.py`, `run_amiga.py` | 6 passed in 116 s (boot 27 s): probes, then refused at start for want of entropy |
| Authentication (host) | `CHECK=auth_check.py ... run_bridge.sh` | direct mode with Bearer in three settings; Basic alternatives |
| Era observability (host) | `make test-era` | 166 PASS, ASan and TSAN |

How to run the hosted ones is in [docs/test-benches.md](../../docs/test-benches.md). O4 shows the
engine's `auto` setting negotiating the modern era in two independent ways:

- against a modern-only endpoint (`NOLEGACY`), where a fallback to legacy could not work, it
  connects and gets answers;
- on a dual-era endpoint, where legacy was possible, the endpoint's own counters show 6 modern
  requests and **0** legacy.

The `legacy` setting is refused by the modern-only endpoint (-32020) and counted as a version
refusal there.

Not run: the bridge's name colliding with a server configured in the engine, WSS with a real
certificate authority, the patched app on m68k, a machine with `entropy.resource` on m68k.

One observation from O5.1: an `mcp.library` endpoint runs one plain tool at a time with the default
two workers (`max_sync = workers - 1`, so that slow tools cannot take the worker that serves
listings). Two calls through two bridges to one endpoint took 2.3 s and 4.5 s for 2 s each. A
program that wants more opens its endpoint with `MCPA_Workers` and `MCPA_MaxSync`; `mcpserver` has no
switch for it.

## Licence

The files here are aros-mcp's (see the repository). The port's files are compiled from its pinned
release under its MIT licence. The patch is a derivative of the port's `opencode.c` and is offered
under the same MIT terms.
