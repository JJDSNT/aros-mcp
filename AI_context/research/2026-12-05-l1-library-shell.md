# L1 of ISSUE-0012: the shell of mcp.library

2026-12-05. Source: `src/lib/mcplib.c`, `src/lib/mcplib_priv.h`; tests `tests/aros/libtest.c`
(`lib.script`) and the control `tests/aros/memloop.c` (`libmem.script`).

## What the shell is

A disk library with a romtag (`RTF_AUTOINIT`), no startup code and no C library. Vectors 1 to 4
are the standard ones; 5, `Query`, is private, for the tests (counts, neutral names). No MCP in it
yet. Version 0, revision 1: nothing outside this repository is to open it.

Expunge is refused while `lib_OpenCnt` or an internal hold count (`b_holds`, zero in L1, kept
for what L2 and L5 start) is not zero; `LIBF_DELEXP` is then set and the last close unloads. An
opener that ends without closing leaves its count: the library stays and refuses expunge
(ADR 006, guideline 4: abandoned references are told apart from live ones in L5, not guessed at).

Read in the AROS sources (`~/AROS-b61`, `rom/lddemon/lddemon.c`): the loader finds the romtag by
scanning the segments for `RTC_MATCHWORD` and a self pointer, calls `InitResident()`, and
checks `FindName()`; its `RemLibrary()` and `CloseLibrary()` replacements `UnLoadSeg()` what the
library's Expunge or Close returns. Its low-memory flush skips libraries whose open is still
being put together. Expunge is called with the base in D0 and A6, as genmodule's.

## Environments

| | hosted x86_64 | m68k, Amiberry A3000/68030 |
|---|---|---|
| image | `~/aros-build-b61-hosted` (`~/AROS-b61` `4173fca3e9`, on master `746c36819d`) | `~/aros-build-b35c-m68k` (master `83004d5cc9`, has #2305) |
| compiler | `~/aros-midihub/.../x86_64-aros-gcc` 10.5.0, the image's own | `~/aros-toolchain-b35` `m68k-aros-gcc` 6.5.0 |
| SDK | the image's | the image's |

upstream/master on 2026-12-05 is `cf305037ad`, 50 commits after `83004d5cc9`; no newer build
exists here and none was made (builds wait to be asked). To be repeated on a current master.
Nothing else ran: no emulator or Xvfb was left from before (checked).

## Results

`libtest`, 22 checks: not loaded at the start; two opens give one base and count 2; a request
for version 1 is refused and the loaded one stays (the loader asked no expunge then:
"refused 0"); expunge while open is refused, counted, delayed, and the last close unloads;
reloaded, the counts are fresh; closed without an expunge asked it stays; expunge when not open
unloads at once; 60 rounds of load, open, close and unload; an opener process that ends
without closing leaves the count at 1 and expunge is refused.

| | hosted | m68k |
|---|---|---|
| libtest | PASS 22 of 22, three runs | PASS 22 of 22, one run (168 s with boot) |
| one load takes (AvailMem) | 3008 to 3024 bytes | 1624 bytes |
| free memory, mean of first 30 rounds minus last 30 | 0 | 0; the same free memory at every 10th round |
| file size of mcp.library | 3696 | 2148 |

Control (`memloop`, hosted): over 60 and 200 rounds mcp.library, `version.library` and
`nonvolatile.library` all end at exactly the free memory they began with; idle rounds right
after boot lose 1.1 MB, the system still starting.

## Mistakes on the way, kept for the next time

- The first runs failed three checks: the test's `CHECK` macro evaluated its condition twice
  (two expunges, two orphan processes). The library was right.
- The memory check failed reproducibly by about 34 KB over 60 rounds: the test ran just after
  boot. `memloop -` shows the drift with no library at all; `lib.script` now waits 8 s. The
  check is the trend between halves against one load, not equality of two readings.

## Not shown by L1

- Abandoned references recovered, `task.resource` (L5).
- The low-memory flush path (`LDFlush`) on this library: only `RemLibrary()` and the delayed
  expunge were exercised.
- Anything of MCP. For L2: the core calls `strlen`, `memcpy`, `memmove`, `memcmp`, `memchr`,
  `strchr`, `strcmp` and `sprintf("%d")` twice (`mcp_host.c`), and no allocator; the
  library must supply these itself or take them from a system library, to be decided there.
