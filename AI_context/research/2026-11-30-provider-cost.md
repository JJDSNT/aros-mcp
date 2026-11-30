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

# Fourth stage (as it was then; twoprov has since become provhost): lifecycle, real providers, one worker, memory, load

## Recovery and identity

The review asked that a success should not settle other operations' responsibilities. Two
places did: an answer in time reset the failures of the session although other calls were
out, and a *late* return erased them. Now: one answer takes one failure off, never below
what is still out; a late return gives memory back and, when nothing is out, leaves one
chance; strikes of an account never go below what its ended sessions still have out.
Serials and generations are 64 bits. Ledger model: 3937170 states, 466597928 checks, the same
nine configurations. Checked apart: duplicates before and after consumption, a slot posted
again and not taken, a former generation, an ended-declared provider that answers, serials
equal in the low 32 bits.

**Progress of a healthy unknown in a shared account.** Demonstrated: while it is in and has
nothing out, it is served, whatever others did. Demonstrated *not* to hold: that it finds
room; the test has it refused for as long as the others stay, and admitted once the
endpoint gives it an account. No more can be had without trusting identities.

## Real providers: `tests/poc/providers`

Hosted x86_64, and emulated m68k (68030, MIDI drivers removed, see below): same results.

| Case | Result |
|---|---|
| CAMD clusters, 107 of them | paged by 8 |
| note sent while a call waits | `note 60 velocity 64` |
| client times out on a call that waits 600 s | provider told, gave it back, next call served |
| ARexx command, return code 10, command not described | result, error, refused before the provider |
| command answered after the deadline | effect unknown; memory came back; next call served |
| two commands kept | refused from then on; **CAMD served meanwhile**; served again once they came back |
| endpoint stopped with a command kept | provider could not end, the program stayed and said so; ended when released |
| application gone without replying | the program stays for good; a second one runs beside it |
| AROSTCP's own port | `QUERY HOSTNAME` answered, bad variable error 5, `KILL` not described: refused |

What they changed: **a provider could not learn that its call was cancelled.** `wake()` now
comes after that too, outside the lock, and `mcp_prov_wanted()` says so. Targeted test,
eight mutants. What they showed and was not changed:

- The provider does not know the deadline of a call, so one that waits cannot answer "nothing
  yet" in time by itself; here the client's argument bounds it.
- A read-only wait that times out reports its effect unknown.
- A program cannot leave while an ARexx message is out. That is right, and it is a cost: code
  and memory stay. For an endpoint meant to be restarted, such a provider belongs in a
  program of its own (not decided here).

Semantic generality, as far as two small providers show it: no special case for either in the
contract, the one addition serves both. **Not shown:** a module (D) or a separate server (A)
of these domains; sound or bulk data; application.library or MIDI-CI.

In the m68k image used (`aros-build-hist-m68k`), opening `camd.library` crashes with
`applemidi` or with `networkmidi2` in DEVS:Midi, each alone, also with a program that uses
nothing of ours (`holdmidi`). Cause not looked for.

## One worker

`tests/bench/load.py`, host, 3 clients of a 200 ms plain tool, median:

| workers | list | deferred, before | deferred, now | plain |
|---|---|---|---|---|
| 1 | 400 to 600 ms | 1008 ms | 801 ms | 600 ms |
| 2 | 2 ms | 3 ms | 2 ms | 600 ms |

A deferred call queued twice, for its dispatch and for its answer. Answers now go first; what
is left above the plain tool is the one running then (200 ms). With one worker that is the
bound and no policy removes it; two workers, one for plain tools, do. The small profile
keeps one worker: a server with slow plain tools should not use it, or should defer them.

## Many providers

Host, 2 workers: 1 to 128 sessions, list 1.4 to 2.0 ms, call 1.5 to 1.8 ms (noise), 64 with 24
hung the same; opening 128 took 2 ms. Found: **the list was refused whole (500) once it did
not fit**, so one provider could blind all. It now goes in pages, and a tool that would not
fit a page alone is refused when it comes. `mcpcall` and the client do not follow cursors
yet. The first version of this wrote past the buffer when the server's own tools filled the
page and the id was long; found through a surviving mutant, reproduced with ASan, fixed.

## Memory pressure

`memhog`, with a host calling every 0.25 s over the tap.

| Left | x86_64 hosted | m68k emulated |
|---|---|---|
| about 700 KB | all served | all served |
| about 120 KB (largest 7 to 14 KB) | reset by the stack, none reached the server; served again after | not inside the window of the calls |
| start of another server at 700 KB | "no memory", clean | the same |

The server allocates nothing after it starts (by construction; `memory before/after` at exit
and 0 bytes a round in provtest are consistent with it). Allocation failing inside
plat_init, DNS-SD or a process start under pressure was not injected.

## m68k text (-m68000 -Os)

| | before ADR 011 | third stage | now |
|---|---|---|---|
| pool | 1112 | 1786 | 1832 |
| server | 6509 | 7858 | 7911 |
| loop | 2682 | 3744 | 3744 |
| plain path in all, with json, schema, http | 22360 | 25451 | 25550 |
| prov, host (only where used) | 0 | 2951, 1541 | 3439, 1947 |

- `mcpserver` linked all of it: the build named every object. From an archive: text 52132 to
  **40284** bytes, and no symbol of providers in it.
- `--gc-sections`: the AROS link has no entry symbol; refused by the linker. `-flto`: larger.
  `-m68020`: 340 bytes less.
- What is left (3190 bytes): turns (about 350), effects in errors (about 260), completion of
  deferred calls (216, could move to a file of its own), profiles in the loop (about 1060).
  Judged worth it: 8% of a 40 KB program, for limits and fairness it uses itself.

## Verification of this stage

`make test`, sanitizers, `make check-plain`; wire 64 checks under ASan and TSan; provtest hosted,
8 rounds twice, balance 4096 once and then 0; hosted wire 37 checks; mutants: 179 of 179 killed, all
files, on this code.
Not repeated: conformance tool, m68k latencies.

# Fifth stage: the trial of ADR 011

`tests/poc/providers/trial.py`: one source for each provider, hosted three ways, 27 calls
with the same expected answers, plus what is left running. Any special case for a domain or
a model would have to be in those two files or in the contract; there is none.

| | C, linked | D, loaded | A, a server each |
|---|---|---|---|
| hosted x86_64 | 27 of 27 | 27 of 27 | 27 of 27 |
| m68k emulated (MIDI drivers removed) | 27 of 27 | 27 of 27 | 27 of 27 |
| asked to end while ARexx has a message | waits, says so, then ends | stays loaded, unloaded once it is back | as C |
| brought back, four times | yes | yes, unloaded and loaded each time | yes |
| application gone with the message | program stays | program and module stay | only that server stays |

A before the limit was told: 26 of 26 in all six. Of nine D runs on hosted one had one call
that never connected (`timeout (HTTP 0)`); three repetitions at once had none. That is how
the AROSTCP issue looks (aros-matter 0013), but it was not traced, so it is only likely.

What the trial says about the models, without choosing: A confines a loss that is for ever to
one program; D keeps code loaded for as long; C neither. The contract is the same.

**Two providers are two.** Not covered: sound or other bulk data, resources (tools only),
providers of other people, real MIDI hardware.

## Started, limits, clock, pages

| Item | Evidence |
|---|---|
| limit told to the provider (`limit_ms`) | a 600 s wait answers "none" in time; parity test, mutant |
| client follows list cursors, bounded to 64 pages | unit test, mutants; `mcpcall` finds tool 120 of 128 across pages |
| start: every failure point | host 26 points; AROS 10 points, 3 rounds: hosted memory 0 and 0, m68k emulated 0 and 72 bytes (not explained) |
| a worker without its signal died silently and the server started | found by the latter, fixed: 6 of 30 before, 0 after |
| deadlines from the time of day | set back in a wait, the old server did not close within 14 s; now after 10.0 s |

m68k `-Os`: plain path 25568 (+3208 since before ADR 011), mcpserver 40664 (monotonic clock and
start check included), prov 3435, host 1961.

Verification: all host tests; wire 64 under ASan and TSan; 37 on hosted AROS; modhost and
provtest on hosted AROS; 199 mutants, all killed, all files, on
this code; the client had none until now, because the harness never ran its test. Two client checks turned
out not to check what they said, and one limit was unchecked. Not repeated: conformance tool, m68k latencies.
