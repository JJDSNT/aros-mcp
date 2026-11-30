# Environments of the tests of 2026-11-30, and what they are worth

Written when the project was suspended. The AROS revision was not checked before testing;
it was asked for and found afterwards. What follows says what each result stands on.

## AROS used

| | hosted x86_64 | m68k (Amiberry, A3000/68030) |
|---|---|---|
| image | `~/aros-build-ipv6-hosted-claude` | `~/aros-build-hist-m68k` |
| sources at the time | `~/AROS-ipv6` `ceb821260f` (2026-11-28, on `a1fd1ccc38`) | `~/AROS-hist` `7323d26abd` (2026-11-14) |
| binaries | **mixed**: kernel 11-19, dnssd.library 11-19, AROSTCP 11-21, mdnsd 11-28 | libraries and AROSTCP 11-14/15; ROM file 11-28, its source revision **not established** |
| not in the sources | #2305 (no effect here: amiga-m68k), final #2307, #2330 | **#2305** (timer.device, cia.resource), #2264, #2304, #2307, #2330, #2332 |
| SDK | same build | `~/aros-build-ipv6-m68k-claude` (`~/AROS-ipv6`), another revision than the image |
| compiler | `~/aros-midihub/build-aros-linux/.../x86_64-aros-gcc` | `~/aros-build-emu68-m68k/.../m68k-aros-gcc` (6.5) |

upstream/master during the day: `83004d5cc9`, `18108b8f10`, `966237fc9f`, `746c36819d`.

The scratch script that set these (`env.sh`) had H, HCC, M, MCC, A, AMIGA_ROM, AMIGA_EXTROM,
AMIBERRY, AMIGA_A2065 pointing to the above; `tools/build-aros.sh` takes AROS_SDK, AROS_CC,
AROS_CFLAGS.

## Two things that disturbed measurements

- An emulator of this project was left running from 03:22 to about 10:10, another from
  10:40 to about 12:00, and several Xvfb. They took more than a core. Every **time** measured on
  2026-11-30 in those hours may be affected, hosted and m68k.
- WSL2 moves the wall clock; the tests use monotonic clocks for that reason.

## Validity

| Result | Stands? |
|---|---|
| host models, mutants, sanitizers, wire, conformance tool | yes: no AROS in them |
| hosted: functional results (wire 37, trial C/D/A, modhost, provtest, starttest, pubtest, clock) | yes, for that image; repeat on a current master |
| m68k: functional results (trial 27 of 27, starttest, lowmem) | yes, **for an AROS before #2305**; the clock there went ahead a second now and then. To be repeated |
| m68k: anything that rests on time (latencies, limits, uptime) | **no**, to be repeated |
| hosted latencies, `load.py` numbers | orders of magnitude only; repeat with nothing else running |
| m68k text sizes | yes (compiler and flags stated); the SDK is of another revision |
| `GetUpTime()` hosted: 3.7 million readings in 20 s, none back, steps of about 5 ms | yes |
| `GetUpTime()` m68k | **not measured**: the run was cut off |
| `camd.library` crash on m68k with `applemidi` or `networkmidi2` | seen on that image only; its drivers are of 11-11. Not looked at on master |
| 72 bytes in one round of `starttest` on m68k | not explained |
| one call of nine D runs on hosted never connected | not traced; looks like aros-matter 0013 |

## Environments to use next time

- m68k: toolchain `~/aros-toolchain-b35` (the linker of `~/aros-build-emu68-m68k` is old: Mesa's
  `egl.library` does not link with it, aros-matter B88); image `~/aros-build-b35c-m68k`
  (master `83004d5cc9`, has #2305) or a build of the then current master.
- hosted: a build of the then current master. `~/aros-build-b61-hosted` (`~/AROS-b61`, the tree of
  #2364, master `746c36819d`) was being brought up to date on 2026-11-30 for the mdnsd PRs. Old images
  do not do: programs built with the current SDK crash on a kernel of mid November.
- Submodules must be checked out before a build (`git submodule status` without `-` or an empty
  tree): an interrupted update leaves them empty and the build fails in rom/dos.
- Before anything: compare the image with upstream/master, read aros-matter's `bugs.md`
  and `current_state.md`, and look for leftover processes (`pgrep -af 'amiberry|AROSBootstrap|Xvfb'`).
- The removed builds `~/aros-build-mcp-hosted` and `-m68k` were incomplete and held no evidence.

## Commands

    make all test check-plain check-noalloc fuzz
    python3 -I tests/host/mutants.py [file...]           # 206 at the suspension
    python3 tests/host/wire.py build/posix_server SCHEMA # build/tsan.sh: setarch -R build/posix_server_tsan
    AROS_CC=... AROS_SDK=... tools/build-aros.sh build/aros-x64
    AROS_IMAGE=... python3 tests/poc/providers/trial.py C|D|A tests/aros/run_hosted.py build/aros-x64 WORK
    ... trial.py D tests/aros/run_amiga.py build/aros-m68k WORK --m68k
    AROS_IMAGE=... python3 tests/aros/run_hosted.py WORK SCRIPT BIN_DIR [--timeout S] [-- HOST COMMAND]
    python3 tests/bench/load.py build/loadserver [fair|many]
    conformance server --url ... --requirements 2026-07-28   # 98 checks passed, 68 failed on 2026-11-30

The harness's `--timeout` is the whole run's; what a call may take is in `trial.py` (`bounds`).
