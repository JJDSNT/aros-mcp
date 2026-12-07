# Phase 2, O8(b) with O9: several remote MCP servers bridged at once (2026-12-07)

[ISSUE-0024](../issues/ISSUE-0024.md). O8(a) is the direct path, where the engine dials the
server. O8(b) is the bridged path: a process on AROS dials the server through mcp.library and
offers its tools to the engine as a client-MCP attachment. O9 is the infrastructure behind it:
several remote servers consumed at once. The maintainer asked that this infrastructure be generic
and reusable by aros-agents, with these properties:

- fault isolation;
- authentication per server;
- each connection managed on its own;
- bounded resources.

## What was built

### Generic: `src/net/mcp_hub` (nothing about OpenCode)

One owner task consumes up to 8 servers (4 by default) through a shared, bounded worker pool.
Calls go through a small caller interface: `mcp_hub_host.c` on POSIX, over `mcp_run_call`, and
`mcp_hub_lib.c` on AROS, over `McpCallCreate`, `McpCallTurn`, `McpCallCancel`, `McpCallRun` and
`McpCallAnswer`.

- **Per server:**
  - name, IPv4 address, port, path, optional Host value;
  - TLS CA and name;
  - bearer token;
  - era (auto, modern, legacy), timeout and number of callers.

  The token and the CA are copied, and the token is wiped on removal. A token without TLS is
  refused unless the entry is marked `lab`.
- **States:**
  - FREE, LISTING, READY, BACKOFF, STOPPED and REMOVING;
  - the catalog has a generation: a new listing after a failure is a new generation;
  - BACKOFF runs from 0.5 to 10 s;
  - a 401 or a TLS failure moves the server to STOPPED: never retried, with nothing sent again;
  - an unreachable server, or one that dies, moves only that server to BACKOFF; its pending calls
    end with effect none.
- **Limits:**
  - at most 2 callers and 4 requests per server, 16 requests in all;
  - arguments up to 8 KB, a CA up to 64 KB;
  - all memory is fixed at init: `mcp_hub_size()` is 13512 bytes on x86_64 Linux.
- **Results:** a call's outcome and its effect are reported apart (MCPR/MCPF). Nothing is repeated
  automatically. An answer is passed without a copy and is valid only during its event.
- **Host tests:** `make test-hub` runs 65 checks under ASan and under TSAN, repeated. TSAN found
  one race, in `free_req`, which read a request's state without the lock; it was fixed (`st_of()`).

### `examples/opencode4aros/server/oca_multi` (the OpenCode side)

- **Attachments:** each bridged server is one, with its own `oca_core` and its own engine link
  (`oca_link`) under its name. All of them share one `mcp_hub`. `oca_att_size()` is 130472 bytes
  per attachment.
- **Each attachment follows only its server:**
  - it is attached while the hub has its server READY with some tools selected;
  - a new catalog generation reconnects that attachment only;
  - a 401 from the engine stops it;
  - its engine link reconnects by itself, with backoff from 0.5 to 10 s.
- **Commands:** add, remove and quit come from any task through a bounded queue. No event carries
  a credential.
- **`oca_core`:** the selection `*` keeps every listed tool, at most 8, and notes any tool left
  out. It is honoured only when the program allows it (`all_ok`, set by `oca_multi`). The
  explicit selection of phase 1 is unchanged.
- **`ocamulti`:** the host program for the benches.
- **`oca_mfront`:** `oca_multi` on its own AROS process ("OpenCode remote bridge", 64 KB stack),
  with a bounded event ring and one signal, as `oca_front` does for phase 1.

### Generic: `src/core/mcp_srvcfg`, how an entry is reached

An entry now has an access field, `direct` or `bridge`.

- The file is written as `mcp-servers 2`, with a fifth field, only when some entry is bridged. A
  file of direct entries stays version 1, readable by the O8(a) app.
- Both versions are read. A version 2 line needs the fifth field, and a version 1 line must not
  have one.
- `build/test_srvcfg`: 45 checks.

### Generic: `src/core/mcp_srvlist`, one origin's two names for one URL

The O8(b) bench found a defect: two entries of one origin under two names for one URL (`aros` and
`wrong`: one server, two tokens) merged into one row. That row kept the first name and state, so
`wrong`'s Error was hidden behind `aros`'s Connected.

- **The new rule:** within one origin, two names for one URL are two rows.
- **Unchanged:** a name given twice is one row, and another origin's entry for that URL joins the
  first of the rows.
- The test that fixed the old rule ("the first name kept") was replaced. `build/test_srvlist`: 40
  checks.

### The app: `patches/0004-bridged-mcp-servers.patch`, on top of 0001 to 0003

- **How a bridged entry is handed over:**
  - the entry goes to `oca_mfront` once the engine's directory is known and the bridge is up,
    with selection `*`;
  - the token is read from its file only to hand it over, then cleared;
  - https needs `BRIDGECA/K`, a PEM file (default `ENV:OpenCode4Aros/mcp-ca.pem`);
  - the URL must hold an IPv4 address;
  - plaintext is allowed only for an entry typed by hand, a lab entry.
- **Refusals:** a refusal by the app (URL, CA or token file) is noted once and shown as Error.
- **The list:** bridged rows show Source Bridge and Access Bridge. Their state is Connected while
  attached, Error when refused or stopped, Disconnected otherwise. Remove takes them.
- **The window:**
  - an Access cycle, Direct or Bridge;
  - beside Token file, the standard `MUII_PopFile` button in a `PopaslObject`, as Bluetooth
    Preferences does. It opens the native ASL file requester, titled "Select the token file";
  - the full path picked fills the field, which stays editable. The file's content is never shown
    or logged;
  - Name and URL on one line; Token file, Access, Add and Remove on the next.
- **An unattended `PROMPT`** waits until every bridged server is attached or refused.
- **`SERVERSLOG`** gains BRIDGE, BRIDGESERVER, BRIDGECALL, BRIDGEREMOVED, BRIDGEEND and MEM lines.
  MEM is `AvailMem` before the bridge and at each first attachment.
- **The bench step `MCPREMOVE`** removes a bridged server once a call through it was answered.

## Results

### Host

- `mcp_hub`: 65 checks under ASan and under TSAN.
- `multi_check.py` with the engine v2.4.5 (`make check-multi`): 24 passed under ASan, 24 under
  TSAN. The run had:
  - four servers at once, two of them with tokens;
  - a refused token, not retried;
  - an unreachable server that came, died (its call: connect, effect none, only it detached) and
    came back with a new generation;
  - a removal, a clean end, and no token in any output.
- The phase 1 bridge bench still passes: 24 of 24.

### Hosted AROS (`tests/aros/ocapp8b.script`, `app_bridge_check.py`): 18 passed, 0 failed

Every server listens on AROS's own loopback, which the engine on the host cannot reach. The
bridged path is therefore the only one that can work.

- **The servers:**
  - `arda`: `ardamcp` with ARDA's four read-only tools, plaintext, a lab entry;
  - `aros`: `mcpserver` with TLS verified by the bridge with `BRIDGECA` (`authn.crt`) and a token;
  - `wrong`: the same server with a wrong token;
  - `late`: `mcpserver` started only once the host asked.
- **Checked:**
  - `arda` and `aros` attached; `wrong` refused alone (401, stopped, never attached, not retried);
  - `late` waiting while its server was unreachable, then attached once it came;
  - the engine offered `arda (4 tools)`, `aros (1 tool)` and `late (1 tool)`, but not `wrong`;
  - one model turn called `arda_sysinfo`, `aros.list_volumes` and `late.list_volumes`; the
    bridge answered all three, and the engine's tool call completed with the three answers;
  - `late` was removed after its call, and the managed file no longer holds it;
  - the rows: `arda` and `aros` Bridge, Bridge, Connected; `wrong` Error; `late` gone;
  - after an engine restart, `arda` and `aros` came back by themselves; nothing was re-applied,
    and `wrong` was not retried;
  - the app ended by itself, and the bridge with it ("answered 3");
  - every list rebuild took at most 2 DateStamp ticks;
  - no token and no password in anything written on AROS.
- **Memory (AvailMem, hosted x86_64):**
  - the fixed blocks are 130472 bytes per attachment and 13512 bytes for the hub;
  - AvailMem fell by 2.82 MB from before the bridge to the first attachment (the bridge process,
    its first engine link and its TLS context), 2.89 MB with two attachments, and 5.17 MB once
    `late` had attached and a call had run.

  These are whole-system differences, not the bridge's own peak. They are recorded as measured,
  not as a budget.
- **The ASL button, driven by `xdotool`:** the native requester opened; picking `C:authn.crt` by
  mouse filled the field with its path. Keys typed from the host did not reach the hosted window,
  so the path was picked with the mouse.
- **Captures:**
  - `img/o8b-bridged-servers.png`: the list;
  - `img/o8b-token-asl.png`: the requester;
  - `img/o8b-token-filled.png`: the field filled.

### Runs that did not count

- **Run 1, stopped by its PID at the first sign:**
  - the first entry was handed to the bridge before the bridge was up, so `oca_multi_add`
    refused it and the app marked it refused for good;
  - fix: `bridge_put` waits for `oca_mfront_up`, and the next turn tries again.
- **Run 2, 16 passed and 2 failed:**
  - the list hid `wrong`, fixed in `mcp_srvlist` (above);
  - the offer check read only the first request to the model, which carried no catalog; it now
    reads every request and saves the system text (`o8b-system.txt`);
  - the other 16 checks passed.
- **Run 3** is the one above.

## Observations and limits

- **"Insufficient randomness" (run 3):**
  - one engine link (`aros`) was closed once with `send: Insufficient randomness`. libcurl's
    OpenSSL backend could not get random bytes for a WebSocket frame's mask;
  - only that link fell; it came back after 500 ms and the run passed;
  - it was not seen in runs 1 and 2;
  - recorded in [ISSUE-0028](../issues/ISSUE-0028.md), next to aros-matter's entropy.resource
    findings. Not fixed here.
- **The plan's other hosted case, remote servers on the host reached from AROS,** was covered on
  the host bench, not on hosted AROS. AROS's loopback is the stronger case for the bridge: only
  AROS reaches it.
- **Left to O10:**
  - legacy and modern servers mixed upstream;
  - TLS refused on a name mismatch;
  - a server restarting while it is attached, through the app;
  - cancellation from either side.
- **Limits stated in ISSUE-0024 still hold:**
  - tools only;
  - the catalog is frozen per connection, with no `list_changed`;
  - at most 8 tools per attachment;
  - an IPv4 address in the URL;
  - one app launch per boot ([ISSUE-0026](../issues/ISSUE-0026.md)).
- **The Token file field is short** in an 800x600 window: it shows the start of the path. Picking
  and editing work.

## The Bluetooth Preferences' icons (evaluated, not adopted)

- **What Bluetooth Preferences does:**
  - its file fields use `PopaslObject` with `PopButton(MUII_PopFile)`, which is now used for
    Token file;
  - its device list draws its own 16x16 images through an `IconListClass`, with state LEDs.
- **The MCP servers list** uses MUI standard images (`\33I[6:n]`) beside each word, chosen in O7
  so that nothing depends on the image alone.
- **What the LEDs would take:**
  - they would make State easier to read at a glance;
  - they need the `IconListClass` and its bitmaps carried into the patch, with their licence
    checked.
- **Recommendation:** keep the standard images in phase 2. Take the LEDs only if the maintainer
  wants them, as a separate change after O10.

## After Ash's independent validation (2026-12-07)

Ash validated `410340a` on QEMU x86_64 and on a Dell Latitude E6320
([their report](2026-12-07-ash-validation-410340a.md)). The corrective step on their findings is
[ISSUE-0029](../issues/ISSUE-0029.md). The app is now built on OpenCode4Aros 1.0.0 with patches
0001 to 0005. On hosted AROS it passed the O8(b) bench again in German (18/0), and `mcpattach`'s
terminal failures were benched apart (12/0). The results above are kept as they were, for 0.8.2.
