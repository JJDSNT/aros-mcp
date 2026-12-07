# Phase 2, O8(a): managing MCP servers on the engine, direct path (2026-12-07)

[ISSUE-0024](../issues/ISSUE-0024.md). Decisions in force:

- persist settings in `ENVARC:` without secrets (2026-12-06);
- plaintext endpoints only by manual configuration in a lab;
- discovery is never trust: no credential from TXT;
- O8 manages connections; O7's list is the view.

O8(a) is the direct path: the engine dials the server. The bridged path is O8(b) with O9.

## What was built

### Generic: `src/core/mcp_srvcfg` (platform-neutral, host-tested; nothing about OpenCode)

The servers a front end manages itself, as entries of name, URL, token file and origin.

- **Fields:**
  - name: 1 to 31 of `A-Z a-z 0-9 _ -`;
  - URL: http or https as `mcp_url_norm` accepts it, never with user info;
  - token file: a path, or empty;
  - origin: manual or found.
- **Plaintext:** `http://` is accepted only for an entry made by hand. A discovered entry must be
  https.
- **Persistence:** a versioned text form, one entry per line (`mcp-servers 1`, then
  `name<TAB>url<TAB>tokenfile<TAB>manual|found`). A line that does not validate is refused and
  counted, never half kept. A name given twice keeps the first.
- **The token is never stored, formatted or logged.** `mcp_srvcfg_token` reads it from its file
  when it is needed: trimmed, printable ASCII only, bounded (511 bytes). On failure the buffer is
  cleared.
- `mcp_sc_name_from` derives a usable name from a discovered instance ("AROS O8" becomes
  "AROS-O8").
- The caller owns the entries; nothing is allocated.
- `build/test_srvcfg`: 36 checks.

### The app (`examples/opencode4aros/patches/0003-manage-mcp-servers.patch`, on top of 0001 and 0002)

- **`oc_app`** gains:
  - `oc_app_mcp_add`: `PUT /api/experimental/mcp/{name}` with `type remote`, `oauth` off,
    `enabled`, and `headers.Authorization: Bearer ...` when there is a token;
  - `oc_app_mcp_remove`: `DELETE`;
  - `oc_app_mcp_refresh`: `GET /api/mcp` alone;
  - `oc_app_mcp_seq`: counts its answers, so that "a fresh list since" can be told.

  The token goes only into the request's body. A failure shows the engine's status and message.
- **The managed file:** `ENV:OpenCode4Aros/mcp-servers`, saved to `ENVARC:` as well. After a
  boot, `ENVARC:` is read when `ENV:` is empty. `SERVERSCFG` names another file (benches).
- **Re-application:**
  - after each connection or reconnection, the next fresh `GET /api/mcp` is compared with the
    file;
  - what the engine lacks is added again, once per connection;
  - a server the engine holds in error (a wrong token: `failed` or `needs_auth`) is present, so it
    is not added again, and it is shown as Error;
  - while a managed server is `pending`, its state is asked again every 3 s.
- **The list:** the engine rows of managed servers carry their URL. They merge with their DNS-SD
  announcement when the URL is the same, so Source shows `Engine+DNS-SD`. This is identity
  confirmed by URL, as O7 required.
- **The window:** under the list are Name, URL and Token file fields, with Add and Remove.
  - Picking a discovered row fills Name and URL. Add saves the entry as found if the URL is still
    the picked row's; otherwise it is manual.
  - Remove acts only on a server this app added.
  - Connect and Disconnect act as before.
- **Bench options:** `MCPADDFOUND name` with `MCPTOKEN file` adds a discovered instance once it is
  seen. `MCPREMOVE name` removes an entry once the engine has it.
- **The log** (`SERVERSLOG`) records `ADD`, `APPLY`, `REMOVE`, `SAVED` and `CONNECTED` lines, with
  names and URLs only.
- **Choice of URL for a discovered server:** its address form
  (`https://192.168.166.2:8443/mcp`). An mDNS name may not resolve on the engine's host. The
  engine verifies the certificate against that address, so the certificate must carry it.

## Bench

`tests/aros/ocapp8.script` with `tests/opencode/app_manage_check.py`, run by `run_aros_host.sh`.

- **Environment:** `AROS_HOST_TAP=1`, `CERTS`, and `NODE_EXTRA_CA_CERTS` set to the test
  authority, so that the engine trusts the AROS endpoint as in `ocauth`.
- **Endpoints on AROS:**
  - 8443: TLS with a token, published as "AROS O8";
  - 8791: plaintext with `PLAINAUTH`, a lab endpoint the engine can reach.
- **The managed file to start from** (`tests/aros/o8-mcp-servers.cfg`):
  - `lab`: the 8791 endpoint, typed by hand, with the wrong token;
  - `gone`: an endpoint to be removed.
- **The app run:** `MCPADDFOUND "AROS O8" MCPTOKEN C:ntoken MCPREMOVE gone SECS 150`. The host
  then restarts the engine.
- `run_aros_host.sh` restarts the engine when the checker creates `engine-restart`, keeping its
  work directory and configuration.

**Result: 14 passed, 0 failed** (the first run). The bench was watched by stage and on the serial
log, and stops itself on a crash signature. No crash or hang occurred. The run took 183 s.

| Check | Result |
|---|---|
| "AROS O8" added from discovery, connected: the engine verified TLS and sent the token read from a file | engine status `connected` |
| `lab`, plaintext by hand with a wrong token | `failed`, shown as Error |
| `gone` applied, then removed (`MCPREMOVE`) | not in the engine |
| Each applied once on the first connection | `APPLY lab`, `APPLY gone`, `APPLY AROS-O8` |
| The added server and its announcement are one row | `Engine+DNS-SD \| Direct \| Connected \| AROS-O8 / AROS O8 \| https://192.168.166.2:8443/mcp` |
| `lab`'s row | `Engine \| Direct \| Error \| lab \| http://192.168.166.2:8791/mcp` |
| The managed file | `lab` (manual, `C:nwrong`) and `AROS-O8` (found, `C:ntoken`); `gone` gone; no token |
| The engine restarted, and the app saw a new connection | two `CONNECTED` lines |
| After the restart | `AROS-O8` connected again, `lab` in error again, `gone` not back |
| Re-applied once each; the server in error not retried | `lab` and `AROS-O8` twice in all; no further `APPLY` 15 s later |
| The app ended by itself with its summary | yes |
| Responsiveness | `SERVERS_END rebuilds 28 redraws 10 longest_ticks 1` (at most 20 ms) |
| No token and no password in anything written on AROS | none |

**Screenshot:** [`examples/opencode4aros/img/o8a-mcp-servers.png`](../../examples/opencode4aros/img/o8a-mcp-servers.png).

### The runner's exit status (fixed, run not repeated)

The run's checker printed 14/0 and exited 0, but `run_hosted.py` recorded "host rc 1". The cause
was in `run_aros_host.sh`, as changed for the restart: under `set -e`, the EXIT trap's `kill
$CPID` failed because the checker had already ended, and that turned the shell's status into 1.

- **The fix:** `|| true` in the trap, and the checker's status kept and returned explicitly.
- **Checked alone** with a stand-in checker: exit 0 gives rc 0, exit 3 gives rc 3.
- The fault acted only after the checker had finished, so the 14 checks stand. The bench was not
  repeated.

## Limits

- **TLS on the direct path** needs the engine's host to trust the endpoint's authority, and the
  certificate to carry the address dialled. AROS cannot provide that trust, which is one reason
  for O8(b).
- **The engine's routes are experimental**, and the work is pinned to v2.4.5.
- **Runtime servers live only as long as the engine.** Re-application is once per connection: a
  server removed from the engine by another client comes back only at the next reconnection.
- **Error covers `failed` and `needs_auth`.** The engine reported `failed` for the wrong token
  here.
- **The managed file holds at most 16 entries.** A bound of the app, not of `mcp_srvcfg`.
- **Add takes plain text fields.** There is no file requester for the token file yet. The images
  are unchanged; the Bluetooth Preferences' images are to be evaluated in O8, by decision.
- **The request body holds the token** while the request is pending, in the port's network layer.
  It is not written anywhere.
- **One app launch per boot** in benches (ISSUE-0026).
- **ARDA** is added by hand as an `http://` lab entry (the O7 note explains why it is not
  discovered). See the demonstration below. Its TLS, authentication and publication are
  [ISSUE-0027](../issues/ISSUE-0027.md).

## Demonstration: ARDA through OpenCode (2026-12-07, after review)

The maintainer asked for a short demonstration only: ARDA in the list and one real call to a
read-only diagnostic tool. The 14 checks above were not repeated.

- **Script:** `tests/aros/ocarda.script` with `tests/opencode/app_arda_demo.py`.
- **On AROS:**
  - the ARDA agent on loopback;
  - `ardamcp` exposing only `arda_version`, `arda_sysinfo`, `arda_memory` and `arda_tasks`, on
    8780, plaintext, without authentication and not published;
  - the managed file (`tests/aros/arda-servers.cfg`) holds one manual lab entry,
    `arda  http://192.168.166.2:8780/mcp`.
- **The call:** the app's `PROMPT` asks for the system's information. The host's fake model calls
  `tools.arda.arda_sysinfo({})` through the engine's code mode.
- **Result: 3 passed, 0 failed.** The run took 153 s, was watched by stage and serial log, and had
  no crash or hang.
  - The engine shows `arda` connected.
  - The call completed with ARDA's real answer: AROS 41 / 1.12, linux-x86_64, exec 51.19, the
    CPU, the DOS time.
  - The row: `Engine | Direct | Connected | arda | http://192.168.166.2:8780/mcp`.
- **Screenshots:**
  - [the list](../../examples/opencode4aros/img/o8a-arda-servers.png), the Status window opened by
    a click on the bench's display;
  - [the call](../../examples/opencode4aros/img/o8a-arda-call.png), the transcript.

Two changes came out of it.

1. **`ardamcp` gains `HOST name`**, as in `mcpserver`. The first run's engine got 403: when
   `ardamcp` is not published, mcp.library's Host check knew only loopback names. `HOST` adds the
   name or address clients use. The first run's other checks were consequences of that 403, so
   the run was repeated once.
2. **An unattended `PROMPT` now waits until every managed server is settled** on the engine (not
   pending, not missing), as it waits for `AROSTOOLS`. Without that, the model's first turn could
   come before the server was there. This is in patch 0003.
