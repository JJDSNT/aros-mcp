# Repetitions on the current master, 2026-12-05

What the suspension of 2026-11-30 left to repeat ([environments](2026-11-30-environments.md),
"To resume"), done on the master build with the bench idle (no build, no other emulator; checked
before each part). Scripts in `tests/aros/` (`start.script`, `pub.script`, `uptime.script`,
`bench.script` new, the others as they were); procedure in [test-benches.md](../../docs/test-benches.md).

## Environments

| | hosted x86_64 | m68k, Amiberry A3000/68030, `cpu_speed=max` |
|---|---|---|
| image | `~/aros-build-mcpmaster-hosted` | `~/aros-build-mcpmaster-m68k` (ROM and image of the same build) |
| source | `~/AROS-mcpmaster`, upstream/master `cf305037ad` (2026-12-05), submodules full | the same |
| compiler | `~/aros-midihub/.../x86_64-aros-gcc` 10.5.0 (the build's own) | `~/aros-toolchain-b35` `m68k-aros-gcc` 6.5.0 |
| SDK | the image's | the image's |
| bench | `run_hosted.py` | `run_amiga.py`, TAP backend, without `pointer.prefs` (below) |

## Results

| Item | hosted | m68k |
|---|---|---|
| trial of ADR 011, linked, C / D / A | 28 answers, 0 differ, 0 outside their time, each; counts as expected | the same |
| `starttest`: every failure point | 10 points, 0 failures; memory 0 then 0 | 10 points, 0 failures; memory **72 then 0** |
| `pubtest`: publication failing at each call | 9 runs, 0 failures | - |
| `clock.script`: time of day set back during a wait | closed after 10.0 s with 408 | - |
| `mod.script` (`modhost`) | answers as expected, "Unknown tool" after unload | - |
| `prov.script` (`provtest`) | as expected; memory balance −71 840 (below) | - |
| `m3.script` + `mdns_peer.py` | 7 checks, 0 failures | - |
| wire, 37 checks (`m1.script`) | 37, 0 failures | 35 of 37: "two workers run together" and "burst", bounds set on hosted |
| `lowmem.script` + host peer | - | 117 answered 200 from the host, 118 accepted and done, none refused; a second server refused with "no memory" |
| `GetUpTime()` 20 s | 11 638 784 readings, none back, no jump, steps 3 to 6.8 ms, 1.7 us each | 276 480 readings, none back, **no jump of 0.9 s or more**, steps 66 us to 15.5 ms, 72 us each |

`ReadEClock()` and `GetSysTime()` alike on both (none back, no jump).

## Latency by model (bench idle; m68k times are of this emulator)

| | hosted | m68k |
|---|---|---|
| S, plain callback, no task switch | 3.7 us | 4.87 ms |
| S+, with a session directory | 4.0 us | 4.87 ms |
| W, through the pool and a worker | 85.1 us | 8.87 ms |
| C, deferred through a provider task | 109.8 us | 11.48 ms |
| A, whole HTTP call, new connection, 50 calls | 400 us, 0 bad, worst 5 ms | 65.2 ms, 0 bad, worst 81 ms |
| D, callback in a module from `LoadSeg()` | below the clock's resolution | 4.90 ms |
| loading the module | below the clock's resolution; 1 888 bytes while loaded, balance 0 | 26.5 ms; 1 008 bytes while loaded, balance 0 |

The numbers of 2026-11-30 (m68k S 6.4, W 10.2 to 10.6, C 13.1 to 13.3, A 68.7 to 69.3 ms, module
41 ms) were taken on an image before #2305 with leftover emulators running; they are not compared
with these as a gain. Hosted stack figures include the hosted system's own use.

## What this settles, and what not

- **`plat_ms()` = `GetUpTime()` on m68k**: confirmed on an image with #2305; no step back and no
  jump in 20 s. The jumps seen on 2026-11-30 belonged to the image before #2305.
- **The 72 bytes of `starttest` on m68k**: seen again, in the first round only; the second round
  keeps 0. A first-use allocation, not something kept by every start.
- **m68k `lowmem`**: now a real result (the one of 2026-11-30 had no contact with AROS).
- **The call that never connected** (one of nine hosted D runs, 2026-11-30): not seen in the runs of
  this day (three linked and nine library trials hosted, each with its D); not traced.
- **The −71 840 bytes of `provtest`**, and the 72 560 of `lifetest` (L5): explained in the
  [L5 evidence](2026-12-05-l5-lifecycle.md): first-use growth of the system in the first run of a
  boot, plus 4 096 bytes of stdout's buffer that the measurement counted; the library keeps nothing.
- **CAMD with its drivers on m68k**: not repeated, by the maintainer's decision (ARDA is the
  demonstrator; CAMD only as the library's regression, `camdprov` in the trial).
- Not repeated: the conformance tool, real hardware.

## m68k crashes and aros-matter B90: additional evidence, not proof

On the master image, two runs of the library (`call.script`, `m1lib.script`) ended with Amiberry
reporting `CPU halted` about 40 s after boot (PCs `0x077ffeda` and `0xfedab008`), before any of
their output existed. The image carries `Prefs/Env-Archive/SYS/pointer.prefs` (32-pixel pointers),
which on the A3000's ECS is the condition of aros-matter B90 (Intuition frees the pointer the
monitor still shows when IPrefs applies a refused one before any screen exists; PR #2437 open, not
in `cf305037ad`).

| | runs | crashed |
|---|---|---|
| with `pointer.prefs` (the image as built) | 9 | 2 |
| without it (removed from the test copy) | every m68k run since: about 25 | 0 |

This agrees with B90 and with aros-matter's control (5 of 5 good without the file). It does **not**
prove the attribution: no trace or alert was taken in these crashes, the counts are small, and the
runs with and without the file were not interleaved under the same conditions. Taking the serial
output (`AMIGA_SERIAL`, as aros-matter's `amiga-run.sh` does) on a crash with the file would be the
next step if it matters. The bench runs without the file meanwhile (`docs/test-benches.md`).
