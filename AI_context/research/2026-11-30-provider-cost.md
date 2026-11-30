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

## Second stage (same day)

Cumulative limits, generations, no static state, profiles, turns for plain tools,
module unloading, hook. Host: 128 mutants then, 0 survived; models of sessions (408356
states), ledger (2928266 states, seven configurations) and turns (618856 schedules), parity
of plain and deferred tools (447 checks), two endpoints in one program, ASan and TSan.

| | Hosted | m68k emulated |
|---|---|---|
| module with a process and deferred answers: answer, hold, refuse unload while lent, unload | yes, 5 cycles, memory within 450 bytes | yes, 1 cycle |
| two endpoints in one program, own plat, loop and profile | yes | yes |
| provtest rounds in one program | -4096 once, then 0 (5 rounds) | about -4130 once, then -24 to 24 |
| end of provider found, hook / search every 100 ms | 0, 0, 7.7 ms / 100 to 104 ms | not measured |
| S, S+ | - | 6.52, 6.50 ms |
| W, C | - | 10.6, 13.3 ms |
| A, small profile | - | 69.3 ms |

Blocks: default profile 312400 bytes (310992 on m68k), small 23760 (23216). m68k text now:
pool 1786, server 7858, loop 3744, prov 2823, host 1489. For a plain program, pool, server
and loop together: 10303 before ADR 011, 13388 now (**+3085**), of which the second stage
1278: turns, profiles, the check of pasted output. Latency of a plain call still not
distinguishable.

### The two numbers left unexplained

- **Memory balance of provtest:** explained. 4096 bytes once per program, 0 in every later
  round: something allocated at the first use, not per round. The -139264 was the first
  run after boot.
- **HTTP failures:** two causes. Refusals by the rate limit (429), as supposed. And about
  0.5% of calls that never connected, 20 s each, which is **not ours**: `connprobe` shows it
  with bsdsocket alone. AROSTCP does not let a new SYN replace a recent TIME_WAIT on the
  same ports unless it lies beyond the window; recorded as aros-matter ISSUE-0013. My first
  guess there (connection phase sound) was wrong: the probe closed with a reset, which
  leaves no TIME_WAIT. The hosted HTTP latencies above include such waits only where said.

### Defects the tests found in this work

| Test | Defect |
|---|---|
| provider model | known effect reported as unknown |
| ledger model | a block never opened accepted generation 0 |
| provider model | arriving and leaving did not mark the tool list changed |
| parity | a plain tool could put invalid JSON on the wire |
| turns | a request given a turn and then cancelled left the others waiting |
| provtest on AROS | server kept a directory whose host was gone; `mcp_host_done()` added |

One m68k run of the whole bench did not finish within 540 s, stopped in provtest; twelve
rounds run apart finished, so it is put down to the time limit and was not reproduced.

## Accounts, reserves, generations (third stage)

| Requirement | Where it is held to |
|---|---|
| endpoint assigns accounts, whatever the session says of itself | `mcp_host.assign`; parity test; mutants |
| budget by account and for the endpoint | ledger model, nine configurations |
| reconnection, new name, new generation do not erase quarantine | ledger model: charge and quarantine at every state |
| reserve protects the recognised from the rest | ledger model: at every state the known provider is served and can leave and come back, also when it was away from the start |
| late or repeated answers do not touch another session | serial per taking; at every state, every wrong serial on every slot changes nothing |
| recovery of health, neither evaded nor permanent without cause | policy written in `mcp_prov.h`; strikes bounded, one answer takes one off, one chance always left; permanent loss leaves only by an explicit act |
| collective exhaustion by several unknown | configurations with three strangers; a stranger that did nothing wrong is served too |
| plain programs pay nothing for it | `make check-plain`: no symbol of sessions, accounts or hosts in pool, server, loop or a plain program |

Ledger model: 3749454 states, 434226883 checks, 0 failures. Before the change the same tests
failed. The gap they showed: an answer repeated, or from a provider wrongly declared ended,
could complete a call of another session that had the slot.

m68k text: prov 2823 to 2951, host 1489 to 1541; pool, server and loop unchanged. C 13.2 ms,
W 10.7, S 6.46, as before within noise. Call slot 34 bytes.

Limits: the model bounds openings to 3, dispatches to 2 or 3 and client timeouts to 1 for each
configuration; larger combinations are not covered. A provider that writes into a buffer
after its time corrupts whoever has it now: accounting does not prevent that. Strikes of the
shared account can be worked off by an accomplice that answers well; they only shorten
patience, so the bytes are what protects.

## What was not tried

- Fairness with one worker: the small profile has one, so a slow plain tool holds it.
- Low memory, real hardware, 68000. A provider that corrupts memory (not contained).
- Deferred answers across the hook with many providers; stale handles in real use.
- The cost of the contract at a size larger than toy providers.

The models stay open. The same session contract served a task (C) and a module (D), and the
plain tool is the same in a program, a module and a separate server (A). Whether that is
the trial ADR 011 asks for is for its review to say.
