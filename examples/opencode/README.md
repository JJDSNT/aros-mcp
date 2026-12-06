# OpenCode bridge (pilot example, experimental)

`mcpattach` puts explicitly selected tools of a native aros-mcp endpoint in front of an
[OpenCode](https://github.com/anomalyco/opencode) engine. It opens the engine's client-MCP
WebSocket outbound from AROS. The engine then calls those tools as an MCP client. The bridge
forwards each call to the native endpoint through mcp.library over loopback. Nothing dials into
AROS.

This is a pilot example and not part of mcp.library or its ABI. Two things it depends on are
experimental: the engine's attachment route and the pieces here. Its scope ends at the evidence
below; it promises no conformance and no support.

Pinned revisions:

- **Engine:** v2.4.5. The binary comes from the release asset `opencode-linux-x64.tar.gz`, sha256
  `51a439e5522d4dd05c2ac8e97cf3cfddeffdc3d4116f644acb901741d940fdff`. Its source is the tag
  `v2.4.5`.
- **aros-mcp:** the commit that adds this file, or any later commit whose benches below pass.
- **OpenCode4Aros:** v0.8.2 was read for the contract only. Nothing here changes it or depends
  on it.

## What it does

- **Catalog.** The bridge fetches the catalog from the native endpoint (`tools/list`) before each
  connection. It keeps only the tools named in `TOOLS`, raw, frozen for that connection. If no
  tool is named, nothing is offered.
- **Calls.** Up to four calls run at once, one per worker task, each with its own mcp.library
  call. A fifth call gets JSON-RPC error `-32003` ("busy"). Nothing is sent for that call.
- **Answers.** The native server's result or error passes through raw, `isError` included. A run
  that did not complete is reported by its outcome and effect:

  | Code | Meaning | Effect |
  |---|---|---|
  | `-32001` | Not carried out | none |
  | `-32002` | Interrupted. It may or may not have happened, and it was not retried. | unknown |
  | `-32004` | Carried out, but the answer could not be handed over | done |

- **Engine cancel.** `notifications/cancelled` from the engine cancels the native call
  (`McpCallCancel`), and no answer is sent. A cancel from the window answers the engine with
  `-32002`.
- **Lost connection.** A connection's end cancels its running calls. Their completions are
  recorded as undeliverable and dropped. Nothing is ever replayed, on that connection or on the
  next. The bridge reconnects with backoff from 0.5 s to 10 s and fetches the catalog again.
- **Threads and UI.** The Zune window (main task) only shows events and posts commands: cancel
  the selected call, reconnect, quit. The WebSocket and the protocol run in a process of their
  own, and the native calls run in the workers. A 100 ms timer in the window logs the longest gap
  between its iterations.
- **Memory.** Everything is a fixed buffer. On m68k that is the bridge's 606 184 bytes, plus four
  mcp.library calls of about 75 KB each, plus 5 × 64 KB of stacks.

## What it does not do

- **TLS.** The WebSocket is plaintext. `oca_ws` is a minimal RFC 6455 client for this pilot only.
  It will be replaced by the separate websocket library (aros-websockets) when that exists, and is
  not to grow into one. Use it on an isolated network only. The password travels as Basic
  authentication.
- **Other MCP features.** There are no resources, prompts, progress or catalog notifications, and
  no tickets (Basic only). The engine's session id is recorded and never used as authority.
- **Era.** The native leg defaults to the legacy era, to match the engine's 2025-11-25 shapes.
  `ERA auto` and `ERA modern` exist.

## Build

```sh
make build/test_oca build/ocabridge            # host: unit test, host bridge (ASan/UBSan)
AROS_CC=.../x86_64-aros-gcc AROS_SDK=.../AROS/Developer sh tools/build-aros.sh OUT
                                               # AROS: OUT/lib/mcpattach (and mcp.library, mcpserver)
```

It also cross-compiles for m68k (112 KB). It has not been run there.

## Run on AROS

```
Copy mcp.library LIBS:
Run C:mcpserver EXPOSE list_volumes test_sleep        ; the native endpoint, loopback only
SetEnv OPENCODE_PASSWORD <the engine's server password>
mcpattach ENGINE <engine IPv4> PORT 4096 TOOLS list_volumes NAME aros
```

On the engine's host, run `OPENCODE_SERVER_PASSWORD=<password> opencode serve --hostname <address
AROS reaches> --port 4096`. The tools then appear to the model as `tools.aros.<tool>` through Code
Mode.

Arguments:

| Argument | Meaning | Default |
|---|---|---|
| `NAME` | The attachment's name, `[a-zA-Z0-9_-]+` | |
| `DIR` | The session location on the engine's host | |
| `NATIVE` | Address of the native endpoint | `127.0.0.1` |
| `NPORT` | Port of the native endpoint | `8765` |
| `ERA` | `legacy`, `auto` or `modern` | `legacy` |
| `TIMEOUT` | Time limit for each native call, in ms | `35000` |
| `LOG` | The event log, JSON lines | `T:mcpattach.log` |
| `NOGUI` | Run without the window | |
| `CMD`, `SECONDS` | Test automation | |

## The direct control (O4)

The engine can also be the client of an AROS endpoint itself, with no bridge. In this mode the
engine dials into AROS, so the endpoint must listen on a reachable address:

```
mcpserver EXPOSE list_volumes test_sleep LISTEN 0.0.0.0 PORT 8765 HOST <AROS address>
```

On the engine, add the server at runtime with `PUT /api/experimental/mcp/aros`
`{"config":{"type":"remote","url":"http://<AROS address>:8765/mcp","oauth":false}}`, or put the
same object in `opencode.json` under `mcp`. Keep `protocol` at its default, `auto`. That
negotiates 2026-07-28 with the AROS endpoint, where cancelling a call stops it. With
`protocol: "legacy"` an interrupted call runs to its end on AROS: the endpoint does not act on
`notifications/cancelled` (ISSUE-0022).

## Evidence

| Bench | What it shows | Result |
|---|---|---|
| `make test` | `test_oca` | 59 checks |
| `make test-opencode-bridge OPENCODE=...` | The host bridge against the engine with a fake model, under ASan/UBSan and under TSAN | 22 checks each |
| `tests/aros/ocae2e.script` with `tests/opencode/run_aros_host.sh` | Hosted AROS, `mcpattach` with its window, the engine on the host | 13 checks, longest window gap 105 ms |
| `tests/aros/ocdirect.script` with `tests/opencode/run_direct_host.sh` | The direct control in three protocol settings | 27 checks |

[docs/test-benches.md](../../docs/test-benches.md) has the commands for each bench. The
[O3–O5 note](../../AI_context/research/2026-12-06-opencode-o3-o5.md) has the results.
