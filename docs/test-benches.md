# Test benches: hosted and m68k

How the AROS tests of this repository are run, written so that nothing depends on a scratch
directory. What each result stands on is recorded with the result (image, source commit,
compiler, SDK); see `AI_context/research/` for the runs themselves.

## Before any run

- Compare the image's source commit with `upstream/master`; read aros-matter's
  `AI_context/bugs.md`, `current_state.md` and `followup.md` for bench problems already known.
- No leftover emulator: `ps -eo pid,args | grep -E 'AppRun|AROSBootstrap|Xvfb' | grep -v grep`
  (not `pgrep -f` with a pattern that is also in your own command line: it finds itself).
- Times are measured with nothing else running (no build, no other emulator).

## Building for a given AROS system

An AROS binary runs only on a system built from a matching SDK. Two differences break at run
time, not at link time (reported by a downstream user, 2026-12-06):

- **Task layout.** Some trees end `struct Task` with `tc_SpinLock` (the SMP kernel after upstream
  21200a1a87 has none; some ABI v1 images have it). It moves every `struct Process` field, and a
  program built for the other layout crashes in its C startup reading `pr_CLI`.
- **Library base on x86_64.** Older headers pass it in r12, current ones as the last C argument.

Our sources read only `tc_UserData` (before the spin lock, at the same offset in both layouts)
and no `pr_*` field. The startup code is the SDK's, so **build once per SDK**:

- `tools/build-aros.sh OUT` with `AROS_CC` and `AROS_SDK`, and optionally:
  - `AROS_RTLIB`: the compiler runtime instead of `-lgcc`, e.g. the path of
    `libclang_rt.builtins` with clang;
  - `AROS_NODNSSD=1` for an SDK without `dnssd/dnssd.h`: nothing is announced, `McpFindRun` gives
    `MCPR_NODNSSD`, and `mcpdiscover` and `pubtest` are not built;
  - `AROS_CFLAGS`, `AROS_BUILD_ID`.
- Every `$VER` (and `mcp.library`'s id string) carries a stamp, by default from
  `tools/aros-build-id.sh`: target, task layout and library-base convention, read from the SDK,
  e.g. `[x86_64-aros/task-nospinlock/base-last]`. `Version C:mcpserver FULL` shows it.
  `make -C examples/opencode4aros aros` stamps `mcpattach` the same way.
- **`objdump -d BIN | grep -c 'mov %rax,%r12'` is not a convention check for gcc builds.** gcc
  keeps a library call's result in r12, which is callee-saved. Our gcc 10.5 binaries built against
  a base-last SDK give 10 (`mcp.library`), 11 (`mcpserver`) and thousands (`mcpattach`). The stamp
  is read from the SDK's own `cpu.h` instead.
- `tests/aros/nodnssdbuild.script`: a no-DNS-SD build on hosted AROS.

Not tested here: a native SMP machine, or an SDK with `tc_SpinLock`.

## Hosted x86_64 (`tests/aros/run_hosted.py`)

- The image, booted as an overlay guest (`tests/aros/guest_overlay.py`) in a private user,
  network and mount namespace (`unshare -Urnm`, no privileges, no change to the host's
  network), with a tap `aros0`, host 192.168.166.1, AROS 192.168.166.2. AROS's `tap.device`
  opens the tap itself.
- The image is a read-only lower layer and is never copied or written (`~/aros-sdk` POLICY
  section 6). What the run writes (programs in C:, the interfaces line, SYS:out) stays in
  WORKDIR/upper, and WORKDIR/layers.txt names the image. Without a mount namespace
  (`AROS_HOST_TAP=1`) the runner falls back to a full copy and says so. `run_amiga.py` uses the
  same overlay (not yet run on m68k after the change, 2026-12-15).
- Images built from the then current master; programs built with that image's own SDK and
  compiler (an old kernel crashes programs built with a newer SDK).

## m68k (`tests/aros/run_amiga.py`): the proven procedure

Recovered on 2026-12-05 from aros-matter (`tools/amiga-run.sh`, `tools/tap-up.sh`, the
`amiberry.log` files kept under `tests/*/out/`), where the network to the emulated Amiga worked
both ways:

- Amiberry (`~/emu/amiberry-dl/squashfs-root/AppRun`) as an A3000, 68030, `cpu_speed=max`,
  8 MB Fast RAM, an **A2065** board (`-s a2065=aros0`) driven in AROS by the SANA-II
  `a2065.device` from `~/emu/drivers/SANA/SANA/dev/devs/networks/`, the system as a UAE
  directory filesystem.
- AROSTCP: `eth0 DEV=DEVS:Networks/a2065.device UNIT=0 IP=192.168.166.2 NETMASK=255.255.255.0 UP`
  appended to `SYS:System/Network/AROSTCP/db/interfaces`.
- **Amiberry must open the tap through its TAP backend.** Its log then says
  `UAENET: TAP: Opening 'aros0' via TAP backend (pre-created)`. It decides that a tap was
  pre-created by reading `/sys/class/net/aros0/tun_flags`.
- aros-matter uses a persistent tap in the host's namespace (`tools/tap-up.sh`, with sudo,
  owned by the user; it disappears when WSL restarts). This repository creates the tap in a
  private namespace instead; there `/sys` is still the host's, so **`run_amiga.py` mounts a
  sysfs of its own namespace** (`unshare -Urnm`, `mount -t sysfs sysfs /sys`), and Amiberry
  finds the tap.
- **Without `pointer.prefs`**: the harness deletes `Prefs/Env-Archive/SYS/pointer.prefs` from the
  copy (`AMIGA_KEEP_POINTER_PREFS=1` keeps it). aros-matter B90: on the A3000's ECS the 32-pixel
  pointer is refused and, when IPrefs applies it before any screen exists, Intuition frees the
  pointer the monitor still shows; the corruption kills the system early in varied forms (seen
  here on 2026-12-05 on the master image: `CPU halted` about 40 s after boot, PCs `0x077ffeda` and
  `0xfedab008`). Not ours; PR #2437 is open. Without the file aros-matter had 5 of 5 good boots.
- An AROS that crashes leaves Amiberry running with the CPU halted: the harness looks for `CPU
  halted` in Amiberry's log, stops, says `AROS CRASHED` and exits 4, keeping the system copy.
- Toolchain for m68k: `~/aros-toolchain-b35` (the older linker of `~/aros-build-emu68-m68k`
  does not link everything; aros-matter B88).

### m68k: staged runs (permanent procedure, 2026-12-06)

A run that waits on one long timeout without evidence of progress is not acceptable. On
2026-12-06 one waited 1 200 s, and another 500 s, before showing that a program never got past
libcurl's init. Every m68k bench follows these rules:

1. **Progress is observed, live.**
   - `run_amiga.py` marks `boot` when User-Startup starts the script. It prints Amiberry's boot
     time apart from the script's time (`boot took 27.3 s; the script ran 87.0 s`).
   - Every file created or changed in `SYS:out`, and the host command's log growing, is printed
     at once with its time since start and since boot. All of it is kept in
     `WORKDIR/stages.txt`.
   - Run it with `python3 -u` in the background, and follow its output with a monitor filtered on
     `^\[|boot took|STALLED|CRASHED|INVALID|AROS script`.
2. **Timeouts by stage, not one for the run.**
   - `--boot-timeout` (150 s; boot was 27 s here with 64 MB Z3 RAM).
   - `--stall` (45 to 60 s without progress after boot).
   - `--stage NAME=S` for a wait the script knows about, such as the host phase after
     `aros-done`. Give such a value only from a run that showed progress up to it.
   - A stall stops Amiberry at once, prints `STALLED: no progress for S s after NAME`, keeps the
     system copy, and exits 5. `--timeout` is only the hard cap.
3. **Scripts mark their steps.**
   - `Echo >SYS:out/stage.NAME x` before and after each long step: network up, server started,
     program begun.
   - A program that may hang runs detached (`Run`). The script waits for its end marker with a
     bounded counter (`If VAL $n GT 20`: `VAL`, or the comparison is textual) and records
     `stage.NAME-hung` before going on.
4. **Minimal programs before the integration** (`tests/aros/stages/`, built by
   `stages/build.sh OUT` for the SDK and `AROS_ARCH`). Each step writes `SYS:out/stage.PROG-STEP`
   with milliseconds since `main`; a step that never returns leaves its `-begin` marker last.
   - `st_crt`: loading a small binary, the C runtime, mcp.library.
   - `st_ssl`: a ~2.6 MB binary with OpenSSL, `RAND_bytes`.
   - `st_curl`: `RAND_bytes`, then `curl_global_init`.
   - `st_curl0`: `curl_global_init` alone.

   The checker reads them first, so a failed integration names its layer.

First results with it (`ocm68k.script`, 68030, max speed, 64 MB Z3):

- Boot took 27.3 s and the script 87 s: 116 s in all, against 1 200 s for the unstaged run.
- `st_crt` reached `main` 0.6 s after it was started; `st_ssl` 1.8 s after.
- `RAND_bytes` refused in 2 to 3 s ("entropy source strength too weak").
- `curl_global_init` never returned, with or without `RAND_bytes` before it (more than 60 s
  observed here, more than 450 s earlier).
- `mcpattach` refused at start with its reason.

### What goes wrong without it, and the reflector

If Amiberry does not find the tap in `/sys`, it falls back to **pcap** (its log: `BPF filter:
(ether dst ... ) and not ether src ...`). Then:

1. the tap has no carrier (`NO-CARRIER`): nobody holds `/dev/net/tun` open, and the kernel drops
   what the host sends to it, ARP included;
2. what Amiberry injects with pcap is a *transmission* on the tap: it goes to whoever holds the
   tap open, not into the host's stack.

AROS still works locally and even transmits (its ARP and mDNS appear in a capture on the tap),
so tests that only look at what AROS sends, or that call from inside AROS, pass; anything that
needs the host to reach AROS fails with `No route to host`. This is how the m68k host-side tests
of 2026-11-30 came to have no contact with AROS (see the correction in
`AI_context/research/2026-11-30-environments.md`).

A **reflector** makes the pcap mode work, and was used for one run on 2026-12-05 before the
cause was found; it is kept here, not in the code, as the fallback for an Amiberry without the
TAP backend:

    fd = open("/dev/net/tun", O_RDWR); ioctl(fd, TUNSETIFF, {"aros0", IFF_TAP | IFF_NO_PI})
    loop: frame = read(fd); if frame's source MAC != the tap's own MAC: write(fd, frame)

Holding the tap gives it carrier; writing back a frame the host did not send delivers AROS's
frames to the host; Amiberry's own filter (`not ether src <its MAC>`) keeps it from seeing them
again. Do not combine it with the TAP backend: the tap cannot be attached twice.

## No silence passes

- A run with a host command (`-- COMMAND`) starts it only after **one valid MCP transaction**
  with AROS: `tests/aros/gate.py` (TCP connection and a `server/discover` whose result names
  protocol 2026-07-28, tried up to 60 s, `--gate IP:PORT` to change the target). Without it the
  harness prints `BENCH INVALID` and exits 3, also when the host command never started.
- `--no-gate` only for a peer that must start before any server answers, and then the peer
  must fail on silence itself.
- The m68k harness also exits 3 if Amiberry fell back to pcap, or if a host command was given and
  the tap was not opened through the TAP backend (a script that never starts the network needs
  neither).
- The peers fail on silence: `lowmem_peer.py` if no call answered 200, `clock_peer.py` if the
  server never closed, `mdns_conflict.py` if no probe from AROS was seen, `mdns_peer.py` and
  `wire.py` on any failed check.

## Building a current master

The first build of a new worktree is a full one (ports included: about as long as a fresh AROS
build). Afterwards, to follow master: `git -C ~/AROS-mcpmaster pull` (with `git submodule update
--init --recursive`), then `tools/build-master.sh` again in the same build directories: only
what changed is rebuilt. Do not move the source trees of reference images or of pull-request
worktrees to get an incremental build.

Submodules must be checked out **and not empty**: an interrupted `git submodule update` leaves
some initialised with only their `.git` file, `git submodule status` shows nothing wrong, and the
build fails much later (seen 2026-12-05: `rom/dos/catalogs` empty, `MSG_STRING_*` undeclared in
`rom/dos/errorreport.c`, also with `-j1`). `git -C <path> checkout -f HEAD` fills them; the
script refuses to start while one is empty.

`tools/build-master.sh` configures and builds hosted and m68k
from a worktree of `upstream/master` with submodules checked out (`git submodule status
--recursive` without `-`). A parallel build of a fresh tree loses generated headers now and then
(aros-matter followup H1: `proto/security.h`, `catalog_version.h` seen here on 2026-12-05);
resuming the build gets past it. Tell it from an empty submodule first: that one fails again
with `-j1`.

## TLS benches (ISSUE-0013)

- Keys: `SAN=... sh tests/tls/mkkeys.sh DIR` (default names `arosbox.local` and 192.168.166.2).
- Host: `make test-tls` builds mbedTLS from the master build's sources (`tools/build-mbedtls.sh`)
  and checks the endpoint against OpenSSL (`tests/host/tls_check.py`), then several TLS endpoints
  and a plain one in one program (`tests/host/tls_multi_check.py`), under ASan and under TSAN with
  an instrumented mbedTLS (`build/mbed-host-tsan`; run under `setarch -R`, as TSAN needs).
- Through mcp.library (T3): `tools/build-tls.sh` also gives `mcptls.library`; `tlslib.script` +
  `tlslib_host.sh` (hosted: refusal without the library, two TLS endpoints at once) and
  `tlslibm68k.script` (m68k: refusal without entropy). The bench directory holds the library as
  `mcptls.bin` (ramlib also searches `PROGDIR:`, which is `C:` there).
- Client (T4): `make test-tls` also runs `tests/host/tls_client_check.py` (certificates made on
  the spot by `tests/host/tls_stub.py`, which needs Python `cryptography`) under ASan and TSAN;
  hosted, `tlscall.script` + `tlscall_host.py` (`tlscall`, `mcpcall`, `mcp.library` and
  `mcptls.bin` in the bench directory; the host serves on 192.168.166.1:9441-9445).
- End to end (T5): `tlse2e.script` + `tlse2e_host.py` (mcp.library, mcpserver, mcpcall,
  mcpdiscover, `mcptls.bin`, `ec.crt`/`ec.key` from `mkkeys.sh` with the default names): an endpoint
  discovered and called on AROS, both sides through the library.
- AROS: `tools/build-tls.sh OUT CC AR SDK` gives `mcpserver` with TLS and `mcpserver-measure`
  (fixed entropy, **measurement only**, for the m68k image that has no entropy.resource).
- TLS ports cannot pass the plaintext gate: the TLS checks run with `--no-gate` and fail on
  silence themselves (their first step needs an answer).
- `run_hosted.py` with `AROS_HOST_TAP=1` runs hosted AROS on the persistent tap of
  `tools/host-tap.sh`, so that the host's Avahi sees it (the TLS acceptance).
- A plaintext endpoint is announced only with `PLAIN`; every bench script that publishes plaintext
  says so.

## Dual-era benches (ISSUE-0021)

- `make test-era` (opt-in, network the first time): installs the test-only Python `mcp` 2.3.0
  (`build/era-venv`, with `uv`) and the TypeScript SDK 1.32.2 and server-everything 2026.8.31
  (`build/era-node`); never a runtime dependency. Runs `tests/host/era_check.py` (D1: the SDK
  clients against `posix_server`, dual and `NOLEGACY`), then `tests/host/era_client_check.py`
  with `build/era_client` under ASan and under TSAN (D2: our client against our server, the
  counting legacy stub `era_stub.py`, the Python SDK server `era_py_server.py` and
  server-everything; servers swapped under a cached call; deadline and cancel in probe and
  handshake).
- `make test-era-tls` (needs the mbedTLS build of `make test-tls`): `tests/host/era_tls_check.py`,
  each mode over TLS against `posix_server_tls`, dual and modern-only.
- `mcpcall`: `MCP_ERA=auto|modern|legacy`, `MCP_SHOWERA=1` prints the era and the probe and
  handshake counts.
- Hosted AROS (D3): `erae2e.script` + `erae2e_host.py` (run with `build/era-venv/bin/python`,
  `AROS_HOST_TAP=1 ... run_hosted.py build/h-erae2e tests/aros/erae2e.script BIN --no-gate
  --trigger aros-done -- build/era-venv/bin/python tests/aros/erae2e_host.py`). BIN holds
  mcp.library, `mcpserver`, `mcpcall` and `eracall` through the library, `mcptls.bin`, `ec.crt`,
  `ec.key`. Four endpoints (dual and modern-only, plain and TLS); AROS calls AROS in each mode;
  then the SDK clients and **Claude Code** (`claude -p` with a throwaway `--mcp-config` and
  `--strict-mcp-config`, so the user's MCP configuration is untouched) call the AROS endpoints.
  The host tap is needed for Claude Code's Internet access. Claude Code keeps a needs-auth cache
  by server name (`~/.claude/mcp-needs-auth-cache.json`); the checks do not depend on its
  start-up status.
- m68k (D3): `eram68k.script` with `ERA_PLAIN_ONLY=1` (no TLS: no entropy; no Claude Code: the
  private namespace has no Internet), through `run_amiga.py` and the same host script.

## OpenCode pilot benches

- `make test-opencode OPENCODE=path/to/opencode`: the client-MCP attachment against the pinned
  engine binary (v2.4.5, `opencode-linux-x64.tar.gz`, sha256 in `tests/opencode/run_pilot.sh`).
  Test-only and opt-in. It makes `build/oc-venv` (`websockets` 17.4), runs `opencode serve` on
  127.0.0.1:4096 with a throwaway password and fresh HOME/XDG directories under `build/oc-pilot`,
  and gives the engine a deterministic local model (`tests/opencode/fake_llm.py`, through the
  built-in OpenAI-compatible provider). `pilot_check.py` opens the attachments itself
  (`attach_responder.py`) and prints PASS, FAIL and OBS lines. 2026-12-06: 33 passed, 0 failed,
  three runs in a row
  ([note](../AI_context/research/2026-12-06-opencode-attach-step2.md)). A full run takes about a
  minute.
- `make -C examples/opencode4aros check OPENCODE=path/to/opencode` (the root
  `make test-opencode-bridge` delegates to it): pilot O3 on the host. The bridge
  (`examples/opencode4aros/server`, over the port's `oc_ws` and libcurl from `deps.sh host`, built
  as `build/oc4a/out/ocabridge` with ASan/UBSan and as `ocabridge_tsan`) sits between the same
  isolated engine and `build/posix_server`, which plays the native endpoint on 127.0.0.1:18765.
  `bridge_check.py` checks:
  - the catalog and the calls;
  - the engine's cancel and the local one;
  - busy: the structured refused event, and the native server's count of what reached it;
  - a lost connection without replay, reconnection, an endpoint that is down;
  - a sanitizer-clean exit.

  2026-12-06: 24 passed, 0 failed under each build. `build/test_oca` (47 checks) runs in
  `make test`.
- Pilot O3 on hosted AROS: `tests/aros/ocae2e.script` with `tests/opencode/run_aros_host.sh`
  (`OPENCODE=... AROS_HOST_TAP=1 python3 tests/aros/run_hosted.py build/h-oca
  tests/aros/ocae2e.script DIR --no-gate --trigger aros-done -- sh tests/opencode/run_aros_host.sh`,
  where DIR holds `mcp.library` and `mcpserver` from `tools/build-aros.sh OUT` (under `OUT/lib`)
  and `mcpattach` from `make -C examples/opencode4aros aros`).
  - **Setup:** the engine runs on the tap address 192.168.166.1:4096. `mcpattach` runs with its
    Zune window and attaches `list_volumes` and `test_sleep` of the loopback endpoint.
  - **Checks:** `aros_check.py` reads the bridge's log and sends the window's commands. It takes
    a screenshot of the Xvfb display during a call when ImageMagick's `import` is present.
  - **2026-12-06:** 13 passed, 0 failed. The window's longest gap was 115 ms.
- OpenCode4Aros with `examples/opencode4aros/patches` on hosted AROS: `tests/aros/ocapp.script`
  with `CHECK=app_check.py sh tests/opencode/run_aros_host.sh`, run the same way. DIR also holds
  `OpenCode` from `make -C examples/opencode4aros port port-aros`.
  - **Setup:** `mcpserver EXPOSE list_volumes`, the production catalog. Before it,
    `EXPOSE test_sleep` without `TEST` must be refused. The app starts only when the host has
    written `engine-up`: the port does not retry its first connection. It runs with
    `AROSTOOLS list_volumes AROSLOG SYS:out/app-tools.log`.
  - **Checks:** `app_check.py`:
    - the attach from the Status window;
    - the catalog, with 1 tool and no `test_sleep`;
    - a call answered with effect done;
    - a screenshot (`examples/opencode4aros/img/opencode-app-aros-tools.png`).
  - **2026-12-06:** 6 passed, 0 failed.
- Pilot O4 on hosted AROS: `tests/aros/ocdirect.script` with `tests/opencode/run_direct_host.sh`,
  run the same way.
  - **Setup:** `mcpserver` listens on 192.168.166.2. There is one dual-era endpoint for each of
    the engine's protocol settings (legacy 8765, auto 8767, 2026-07-28 8768) and one modern-only
    endpoint (`NOLEGACY`, 8766). The engine, on 127.0.0.1, adds them at runtime and is their
    client.
  - **Checks:** `direct_check.py`:
    - for each setting: the call, the interrupt, disconnect, connect and removal;
    - then `auto` and `legacy` against the `NOLEGACY` endpoint;
    - last, it writes `host-done` and reads each endpoint's era counters, printed when it stops
      (ADR 014).
  - **2026-12-06:** 37 passed, 0 failed. Counters (modern/legacy/version refused): legacy 0/7/0,
    auto 6/0/0, 2026-07-28 6/0/0, `NOLEGACY` 3/0/2.

### O5.1 benches (ISSUE-0025)

- **Host:** `CHECK=o51_check.py POSIX_SERVER=build/posix_server POSIX_SERVER_TLS=build/posix_server_tls
  sh tests/opencode/run_bridge.sh OPENCODE build/oc4a/out/ocabridge build/posix_server WORK`
  (then with `ocabridge_tsan.sh`). `PARTS` selects some of `eras clients cancels wss native_tls`.
  - **eras:** one native endpoint per bridge era (auto, modern, legacy) and a `NOLEGACY` one, read
    from their era counters; the engine's answer compared, names normalised.
  - **clients:** two bridges in one location, in parallel; a third under a taken name.
  - **cancels:** `OCA_TEST_GATE=1` holds each worker at HANDED and ARMED until `release`; the
    engine's cancel and the local one at each; nothing must reach the native server.
  - **wss:** `o51_tls.TlsFront` terminates TLS in front of the engine; right and wrong CA.
  - **native_tls:** `posix_server_tls` with a fresh certificate; right and wrong CA.
  - Needs `openssl` on the host. **2026-12-06:** 27 passed, 0 failed, each build.
- **Hosted AROS:** `tests/aros/oc51.script` with `CHECK=aros51_check.py CERTS=DIR`. DIR holds
  `mcp.library`, `mcpserver`, `mcptls.bin` (a TLS build: `mcptls.library`), `mcpattach`, and the
  certificates from `python3 tests/opencode/aros51_certs.py DIR` (python3-cryptography). Hosted
  AROS keeps local time, behind UTC here: the certificates start two days back, or TLS refuses
  them as not yet valid. Twelve `mcpattach NOGUI` bridges; at the end the endpoints' counters.
  **2026-12-06:** 24 passed, 0 failed.
- **Hosted AROS, the app unattended:** `tests/aros/ocapphl.script` with
  `CHECK=app_headless_check.py`: `OpenCode ... AROSTOOLS list_volumes PROMPT ... SECS 75`; the
  prompt waits for the attachment, and the summary line must say `aros tools attached, 1 answered`.
  **2026-12-06:** 7 passed, 0 failed.
- **m68k:** `tests/aros/ocm68k.script` with `run_amiga.py` and `CHECK=m68k_check.py`, staged as
  above. Run it as `python3 -u run_amiga.py ... --boot-timeout 150 --stall 45 --stage aros-done=90`
  with `AMIGA_FAST_MB=64` and `AROS_HOST_TAP=1`. DIR holds the m68k `mcp.library`, `mcpserver`,
  `mcpattach` (`AROS_ARCH=m68k`) and the `st_*` probes. **2026-12-06:** 6 passed in 116 s:
  - the probes as described;
  - `mcpattach` refused at start ("no entropy source");
  - the native endpoint unaffected.
- **Authentication evidence (host):** `CHECK=auth_check.py AUTH_PROBE_TOKEN=x OC_MCP_JSON='{...}'
  sh tests/opencode/run_bridge.sh ...`. `OC_MCP_JSON` is an `mcp` object that `run_bridge.sh`
  adds to the engine's `opencode.json`: one server `envstatic` at 127.0.0.1:18799 with
  `Authorization: Bearer {env:AUTH_PROBE_TOKEN}`.
  - **Direct mode:** a recording front (401 without the right Bearer) before `posix_server`, in
    the three protocol settings.
  - **Engine:** Basic, `auth_token`, Bearer, the client-MCP ticket, pairing.
  - Notes: [opencode-auth](../AI_context/research/2026-12-06-opencode-auth.md),
    [ADR 015](adr-015.md).
- **ADR 015, implemented (2026-12-06):**
  - `make test-auth`: `auth_endpoint_check.py`. Our TLS server (ASan/UBSan) with `TOKEN_FILE`; our
    client with `ERA_TOKEN_FILE` in each mode; raw TLS requests; rotation; the start-up rules; no
    token in any output.
  - The engine against our endpoint: `PARTS=native CHECK=auth_check.py` with
    `AUTH_CERTS=build/auth-certs` (from `tls_stub.make_set`), `POSIX_SERVER_TLS` and
    `NODE_EXTRA_CA_CERTS=$AUTH_CERTS/ca.crt` (the engine must trust the test authority at start).
  - `make test-auth-opencode OPENCODE=...`: `pair_check.py`. It starts and restarts the engine
    itself (127.0.0.1:4096), with `posix_server_tls` and a token as the native endpoint and
    `ocabridge` paired. Covered: pairing, a code refused, the stored token reused, reconnection
    after a restart, invalidation by a new password, an expired token, pairing again, the native
    token wrong or missing, and no credential in any output. `PAIR_EXPIRY=1` adds the 300 s code
    expiry.
  - Hosted AROS: `tests/aros/ocauth.script` with `CHECK=aros_auth_check.py CERTS=DIR
    NODE_EXTRA_CA_CERTS=DIR/authn.crt` (`run_aros_host.sh`, `AROS_HOST_TAP=1`, `--trigger
    aros-done`).
    - DIR: the lib build's `mcp.library`, `mcpserver` and `mcpcall`, `mcpattach`,
      `mcptls.bin`, and `aros51_certs.py DIR` (`authn.crt/.key` for 127.0.0.1 and 192.168.166.2,
      and `ntoken`, `nwrong`).
    - The host drives the bridges by writing `SYS:out/next.script`; the script runs each step in
      a process of its own. A nested `Execute` lost the script's loop.
    - `run_aros_host.sh` now refuses to start when 192.168.166.1:4096 already answers. An engine
      left by a run killed before its trap had answered in place of the new one.
- `run_hosted.py` now waits up to 30 s for the host command after the AROS script ends: its rc was
  read as None when the host side finished a moment later.

## Phase 2 benches (ISSUE-0024)

### O6: discovery followed over time

- **Host:** `make test` runs `build/test_disc` (the `mcp_disc` directory, 29 checks).
- **Hosted AROS:** `tests/aros/o6watch.script` with `run_hosted.py ... --no-gate --trigger aros-done
  -- python3 -u tests/aros/o6watch_host.py`, with `AROS_HOST_TAP=1` and Avahi on the host
  (`avahi-publish`). The bench directory holds `mcp.library`, `mcpserver` and `mcpdiscover`
  through the library, `mcptls.bin`, and a certificate and key as `authn.crt` and `authn.key`
  (from `tests/opencode/aros51_certs.py`).
  - The host publishes, aliases and withdraws instances, 40 of them beyond the bound of 32.
  - It reads `SYS:out/watch.log` as it grows, complete lines only.
  - It drives the script with `stop-server` and `stop-watch`.
- **m68k:** `tests/aros/o6m68k.script` with `run_amiga.py ... --boot-timeout 150 --stall 60
  --trigger aros-done -- python3 -u tests/aros/o6watch_host.py` and `O6_M68K=1`.
  - The bench directory holds the m68k `mcp.library` and `mcpdiscover`.
  - There is no endpoint and no TLS. Waits are scaled by `O6_SCALE` (default 3).
  - `Avail FLUSH` runs at four points, and `WATCH mem` gives the process's own figures.
- **m68k, start and stop cycles:** `tests/aros/o6cycles.script` with `o6cycles_host.py`, as above.
  The host keeps 40 instances published; eight complete `WATCH 40` cycles, each followed by
  `Avail FLUSH`, against a base taken after the announcements settled.
- Run the hosted and m68k benches one after the other, never together: both publish the same
  instance names on the host's Avahi.
- **AmigaDOS `If` has `EQ`, `GT` and `GE`, not `LT`.** On AROS an `LT` test was taken as true
  without an error, and a loop never ended. Count up with `GE` and `Skip` out
  (`tests/aros/loopcheck.script` checks both forms).
- **Stopping a runner:** `run_amiga.py` stops Amiberry's session and the host command on SIGTERM
  or SIGINT. Before that, a killed runner left the emulator writing into the next run's directory
  by path. Stop runners by PID, then check that no `AppRun`, `Xvfb` or `avahi-publish` is left.
- Results: [the O6 note](../AI_context/research/2026-12-07-opencode-o6.md).
- `run_hosted.py` also stops AROS's session and the host command on SIGTERM or SIGINT, and
  `run_aros_host.sh` traps TERM and INT so that its EXIT trap stops the engine.

### O7: one "MCP servers" list

- **Host:** `make test` runs `build/test_srvlist` (`mcp_srvlist`, 38 checks).
- **Hosted AROS:** build the app (`make -C examples/opencode4aros port-aros`). The bench directory
  holds `mcp.library`, `mcpserver`, `OpenCode`, `mcptls.bin`, `authn.crt` and `authn.key`. Run with
  `AROS_HOST_TAP=1`, `OPENCODE` set to the pinned engine, and Avahi on the host:

  ```
  CHECK=app_servers_check.py ... run_hosted.py WORK tests/aros/ocapp7.script BINDIR --no-gate \
      --timeout 400 --trigger aros-done -- sh tests/opencode/run_aros_host.sh
  O7_PART=nodiscover CHECK=app_servers_check.py ... run_hosted.py WORK2 tests/aros/ocapp7nd.script ...
  ```

  - The host adds `hostsrv` to the engine (with an `Authorization` header that must never show)
    and publishes a `hostsrv` instance too, so that one name stands for two endpoints. It then
    withdraws the instance.
  - It reads the app's `SYS:out/servers.log` (`SERVERSLOG`) and takes the screenshot
    `WORK/o7-servers.png`.
- **One app launch per boot.** A second launch of the app in one boot hangs or crashes, with or
  without 0002 ([ISSUE-0026](../AI_context/issues/ISSUE-0026.md)).
  `tests/aros/ocapp7rep.script` (`CHECK=app_rep_check.py`) repeats launches for that issue.
- **The app's summary without `PROMPT`** is FAIL with rc 5 (no session). Checks on such runs ask
  that the app ended by itself, not for rc 0.
- Results: [the O7 note](../AI_context/research/2026-12-07-opencode-o7.md).

### O8(a): servers managed on the engine (direct)

- **Host:** `make test` runs `build/test_srvcfg` (`mcp_srvcfg`, 36 checks).
- **Hosted AROS:** `tests/aros/ocapp8.script` with `CHECK=app_manage_check.py`, `CERTS` and
  `NODE_EXTRA_CA_CERTS=$CERTS/authn.crt`.
  - The bench directory holds `mcp.library`, `mcpserver`, `OpenCode`, `mcptls.bin`, `authn.crt`,
    `authn.key`, `ntoken` and `nwrong` (from `aros51_certs.py`), and
    `tests/aros/o8-mcp-servers.cfg` copied as `mcp-servers.cfg`.
  - The checker restarts the engine by creating `AROS_OUT/engine-restart`; `run_aros_host.sh`
    restarts it and creates `engine-restarted`.
- **Watching a run:** follow the stage files and the checker's lines, and grep `serial.log` for
  `Program failed`, `Trap signal` and `BAD handler`. Stop the runner by PID on the first one,
  instead of waiting for `--timeout`. Set `--timeout` near the expected duration (about 330 s
  here, for a run of 183 s).
- **The ARDA demonstration:** `tests/aros/ocarda.script` with `CHECK=app_arda_demo.py`. The bench
  directory holds `mcp.library`, `ardamcp`, `OpenCode`, and `tests/aros/arda-servers.cfg`; no
  certificates. Its screenshots are taken in the bench's directory, and the Status window is
  opened by `xdotool` on the bench's display.
- Results: [the O8(a) note](../AI_context/research/2026-12-07-opencode-o8a.md).

### O8(b) with O9: several remote servers bridged at once

- **Host:**
  - `make test-hub`: `mcp_hub`, 65 checks, under ASan and under TSAN;
  - `make test` runs `build/test_srvcfg` (45 checks) and `build/test_srvlist` (40 checks);
  - `make -C examples/opencode4aros check-multi OPENCODE=/absolute/path/opencode` runs
    `multi_check.py` with `ocamulti` under ASan, then under TSAN. The engine's path must be
    absolute, because the runner changes directory.
- **Hosted AROS:** `tests/aros/ocapp8b.script` with `CHECK=app_bridge_check.py` and `CERTS` (for
  `ntoken` and `nwrong`).
  - The bench directory holds `mcp.library`, `mcptls.bin`, `mcpserver`, `ardamcp`, `OpenCode`,
    `authn.crt`, `authn.key`, `ntoken` and `nwrong`.
  - It also holds two files from `tests/aros/`: `o8b-mcp-servers.cfg`, copied as
    `mcp-servers.cfg`, and `o8b-late.script`, copied as `late.script`.
  - Every server listens on AROS's loopback.
  - The checker starts the late server by creating `AROS_OUT/start-late`, and restarts the engine
    as in O8(a).
  - `UI_WAIT=N` adds an interactive phase of N seconds for the Token file's ASL button. Lines
    appended to `AROS_OUT/ui-cmds` (`click X Y`, `type TEXT`, `key KEY`, `shot NAME`, `done`) are
    carried out with `xdotool` on the bench's display. Typed keys do not reach the hosted window;
    use the mouse.
  - The checker saves the model's system text (`o8b-system.txt`) and its requests
    (`o8b-llm.jsonl`) in the bench's directory.
- **Watching a run:**
  - follow the stage files, the app's `BRIDGE` and `MEM` lines in `servers.log`, and the serial
    log;
  - stop the runner by its PID on the first sign of a crash or a stuck stage;
  - `--timeout 520` covers a run of about 345 s with `UI_WAIT=90`.
- Results: [the O8(b) and O9 note](../AI_context/research/2026-12-07-opencode-o8b-o9.md).


### ISSUE-0029: the corrective step on Ash's validation of 410340a

- **Host:** `CHECK=fault_check.py POSIX_SERVER=build/posix_server POSIX_SERVER_TLS=build/posix_server_tls
  sh tests/opencode/run_bridge.sh OPENCODE build/oc4a/out/ocabridge build/posix_server build/oc-fault`.
  - It covers the bridge's terminal failures and `ocabridge`'s exit status: a token the library
    refuses, a well-formed wrong token, a wrong authority, TLS against a plaintext endpoint
    (transient, retried), the engine's 401 and an ordinary end.
- **Hosted AROS:** `tests/aros/ocfault.script` with `CHECK=aros_fault_check.py` and `CERTS`.
  - `CERTS` comes from `aros51_certs.py DIR`, plus `nshort`, a file holding `wrong`.
  - The bench directory holds `mcp.library`, `mcptls.bin`, `mcpserver`, `mcpattach` and the
    files of `CERTS`.
  - Each `mcpattach` runs in the foreground of its step, which records `$RC`. The step starts
    with `FailAt 21`: with the default of 10, a return code of 10 ends the step script before
    its `Echo`, which cost a run.
- **The patched 1.0.0 app:** `tests/aros/ocapp100.script` is `ocapp8b.script` with `LANG
  deutsch`. Besides the O8(b) files, the bench directory holds `OpenCode.de.catalog` (from
  `make port-catalogs`, `Catalogs/deutsch`). `SERVERSLOG` stays English, so
  `app_bridge_check.py` reads it unchanged; the screenshots show the German window.
  - For Brazilian Portuguese (patch 0006), run the same script with `deutsch` replaced by
    `portuguese-brazil` and `OpenCode.de.catalog` by `OpenCode.pt.catalog`.
- Results: [ISSUE-0029](../AI_context/issues/ISSUE-0029.md).

### O10: the integrated bench that closed phase 2

- **Hosted AROS:** `tests/aros/ocapp10.script` with `CHECK=app_o10_check.py` and `CERTS`.
  - The bench directory holds `mcp.library`, `mcptls.bin`, `mcpserver`, `OpenCode`, `front.crt`
    and `front.key` (from `aros51_certs.py`).
  - It also holds `bridgeca.pem` (`authn.crt` and `front.crt` concatenated), and two files from
    `tests/aros/`: `o10-mcp-servers.cfg`, copied as `mcp-servers.cfg`, and `o10-mod.script`.
  - The checker starts `tests/host/era_stub.py --host 192.168.166.1` itself.
  - It stops and restarts `mod` by creating `kill-mod` and `start-mod`.
- **2026-12-07:** 17 passed, 1 failed, accepted by the maintainer. The failed check expected a
  detach that the scenario did not need. See the
  [results](../AI_context/research/2026-12-07-o10-results.md) before reusing that check.

### ISSUE-0010 and ISSUE-0027: the plaintext policy and ardamcp over TLS

- **Hosted AROS:** `tests/aros/oc0027.script` with `CHECK=app_0027_check.py`, `CERTS` (holding
  `ntoken` and `nwrong`), `NODE_EXTRA_CA_CERTS=authn.crt` and `AROS_HOST_TAP=1`.
  - The bench directory holds `mcp.library`, `mcptls.bin`, `mcpserver`, `ardamcp`, `mcpdiscover`
    (the library builds), `OpenCode` 1.0.0, `authn.crt`, `authn.key`, `ntoken`, `nwrong`, and
    `tests/aros/i0027-servers.cfg`.
  - The ARDA agent is the image's `SYS:Developer/Debug/ARDA`.
- **2026-12-07:** 16 passed, 1 failed: the discovery check's pattern, corrected since. See the
  [note](../AI_context/research/2026-12-07-i0010-i0027.md).
- **Since ISSUE-0010,** every bench that serves plaintext off loopback passes `LABPLAIN`.

## The official conformance tool and the Inspector (ISSUE-0004)

- **Setup:** install `@modelcontextprotocol/conformance@0.2.0-alpha.12` and
  `@modelcontextprotocol/inspector@2.18.0` with `npm install --ignore-scripts` in a scratch
  directory.
- **Server:** start `build/posix_server PORT`; add `NOLEGACY=1` for modern only. Then run
  `conformance server --url http://127.0.0.1:PORT/mcp --requirements 2026-07-28` (or `2025-11-25`)
  `-o DIR`.
- **Client:** `conformance client --command "python3 tests/host/conformance_client.py
  build/mcpcall" --requirements REV -o DIR`.
- **Inspector:** `mcp-inspector --cli http://127.0.0.1:PORT/mcp --method tools/list`. Give it a
  scratch `HOME`, since it keeps a catalog there.
- **Results and their classes:** see the
  [note](../AI_context/research/2026-12-07-i0004-conformance.md). Failures are expected for what we
  do not offer: read the classes before taking a failure for a defect.


## Stage A/B library and mcpattach lifetime fixtures

For the deterministic HTTP cleanup test, add `AROS_CFLAGS=-DMCP_TEST_CALL_LIFETIME`
to `tools/build-aros.sh` and run `tests/aros/call.script` against `OUT/lib`.
For the async composition and resource test, use a normal build, copy the
linked `OUT/mcpserver` to `OUT/lib/mcpserver-linked`, then run
`tests/aros/async.script` with `OUT/lib`. The fixtures' own return code and
`PASS` marker are authoritative. The emulator harness can exit cleanly even
if the DOS script wrote a failing fixture return code.

The hosted authentication lane can check ISSUE-0033 with
`ATTACH_LIFETIME=1 CHECK=aros_auth_check.py`. To exercise the OpenDevice failure,
make an additional native binary with the existing SDK, overriding
`AROS_CC` with the compiler path followed by
`-DMCPATTACH_TEST_TIMER_OPEN_FAILURE`, and supply the normal
`AROS_BUILD_ID` explicitly. Use a separate absolute `OUT`. Stage its
`mcpattach` as `C:mcpattach-timer-fail` and set `ATTACH_TIMER_FAIL=1`.
This keeps the normal executable free of the injected failure. The Shell's
signal diagnostics can appear in command-specific redirected output as well
as in the parent Shell log.

## Stage C managed HTTP client

Build the native library and `hubtest` with `tools/build-aros.sh`. Stage
the linked `OUT/mcpserver` as `mcpserver-linked` alongside them, then run
`tests/aros/hub.script` with the matching image and SDK. The script emits
progress before network start and before creating peer processes. Read
`SYS:out/hub.log` for the native check and return code.

To run the B pin in the same session, stage its original `asynctest` as
`b-pin-test`. To measure the managed tasks' exercised stack depth, also
build with `AROS_CFLAGS=-DMCP_TEST_HUB_STACK` and stage the two instrumented
outputs as `mcp-probe.library` and `hub-probe`. The matched test pair
switches the installed library after the preceding test expunges its
library. Use the normal variant for memory observations. The stack probe
covers the sampled plaintext paths and leaves a safety margin around the
active frame.
