# Provider contract: function and incremental cost

ADR 011, requirements R1 to R5 and R7. Source: `tests/bench`, `tests/aros/provtest.c`.
Hosted: linux-x86_64 image `aros-build-ipv6-hosted-claude`. m68k: `aros-build-hist-m68k`
in Amiberry (A3000, 68030, `cpu_speed=max`), programs built `-Os` for 68000.
**m68k times are of that emulator.** Compare within a column only. One run each.

## Function

| | Host | AROS hosted | m68k emulated |
|---|---|---|---|
| exhaustive model, 291399 states | 0 failures | - | - |
| threads under TSan | clean | - | - |
| mutants of pool and provider | 48, 0 survived | - | - |
| deferred answer from another task | yes (wire tests) | yes | yes |
| stuck call: 504, effect "unknown" | yes | yes | yes |
| refusing while quarantined, others unaffected | yes | yes | yes |
| heals only when the call really returns | yes | - | - |
| provider session gone: 503, not listed, name unknown | yes | yes | - |
| provider process ends holding a call, found by task id, session reopened | - | yes | - |
| old block still lent: no new session | yes | - | - |
| change marks coalesce | yes | - | - |

## Cost for a program of plain callbacks (does not link the module)

m68k, text in bytes, before (`a8ef157`) and now:

| Object | Before | Now | Why |
|---|---|---|---|
| mcp_pool | 1112 | 1416 | states, effect, hand-over |
| mcp_server | 6509 | 7511 | failure with effect, directory hooks, completion (210) |
| mcp_loop | 2682 | 3183 | failure answers, deferred results |
| total | 10303 | 12110 | **+1807** |

Memory: `mcp_loop` 322874 to 323010 bytes (+136). Latency of a plain call: not
distinguishable, m68k 6.37 ms without the module and 6.39 to 6.41 ms with it; hosted 5.6
to 6.6 us with clock noise of that size. Part of the text is R5, which every program
gets; `mcp_server_complete` and the directory hooks are not needed by a plain one and
could be separated. **Done is not free**: 1.8 KB on m68k, to be trimmed or accepted.

## Cost for a program that uses sessions

| | m68k | 64-bit |
|---|---|---|
| module text (mcp_prov + mcp_host) | 3178 | - |
| session | 68 bytes | 96 |
| call slot, plus its buffer | 30 bytes | 56 |
| directory | 36 bytes | 72 |
| request, growth included | 22 bytes | 40 |
| provider task stack used in the bench | 242 | 2000 to 2300 |
| worker stack used in the bench | 834 | 2600 to 2800 |

The hosted stack figures include what the hosted system itself uses. On top comes the
provider's own process with whatever stack it asks for (16 KB in the test).

## Latency by model

| | Host | Hosted | m68k emulated |
|---|---|---|---|
| S, plain callback, no task switch | 4.9 us | 5.6 to 6.6 us | 6.4 ms |
| D, callback in a module from LoadSeg() | - | 6.1 us | 6.6 ms |
| W, plain callback through pool and worker | 136 us | 130 to 133 us | 10.2 to 10.4 ms |
| C, deferred through a provider task | 292 us | 180 us | 13.1 ms |
| A, whole HTTP call, new connection | - | 667 us (60 calls) | 68.7 ms |

So on this m68k C adds about 2.6 ms to W, against 58 ms that HTTP adds; parsing and
checking the request is half of W. Module: LoadSeg() 41 ms, 1008 bytes while loaded, all
returned on unload; hosted 1904 bytes.

A second hosted HTTP run of 200 calls had 62 failures at 100 ms each. The server's rate
limit (50 per second) would do that; the failures were not examined, and that run is not
used.

## What was not tried

- D with deferred answers: the module would need the session calls handed to it.
- A with several endpoints in one program: the loop is still one per program (R13).
- Fair use of workers by synchronous providers (R4), health by repeated timeouts in a
  running system, and quarantine beyond one session block.
- The end-of-task hook: `provtest` looks for the task id every 100 ms.
- Memory balance of provtest: -71872 on the first run and -4112 on the second, with stdio
  and network opened in between; not traced.
- Low memory, real hardware, 68000.
- 323 KB of buffers per endpoint, 8 connections of 37 KB each, is by far the largest cost
  of any model on a small machine, and was there before. It should become a choice.

The models stay open. One contract served S, D (synchronous) and C; that is not yet the
trial ADR 011 asks for.
