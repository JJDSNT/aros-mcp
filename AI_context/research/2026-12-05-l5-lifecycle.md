# L5 of ISSUE-0012: expunge with everything, and tasks that go without cleaning up

2026-12-05. Source: `src/lib/mcplib_life.c` (new), and in `mcplib.c` (opener table, `unload`,
`Query`), `mcplib_ep.c` (orphaned endpoints, the endpoint's tick, sessions' task identity),
`mcplib_call.c` (running calls counted, abandoned calls, the library's list of calls). Test
`tests/aros/lifetest.c` (`life.script`). Design: ISSUE-0012, "L5 design".

## What it is

- **Why an expunge is refused, visible**: `Query(MCPQ_WHY)` gives bits: live openers, endpoints
  in use, orphaned endpoints not yet freed, client calls running, provider sessions pinned. And
  counts: opens recovered, endpoints reclaimed, calls running, call blocks alive, whether
  task.resource tells the library of tasks that go.
- **Abandoned, recovered** (guideline 4):
  - the opens of a task that is gone are taken off the open count (a table of 16 openers by
    `GetETaskID()`; opens beyond it are counted and never recovered);
  - an endpoint whose creator is gone, or let go of the library (closed its last open), is
    orphaned: its own process stops the loop; the next expunge frees it once its process is gone
    and nothing of it is pinned;
  - a provider session whose wake task is gone forgets the task at once (nobody signals a dead
    task) and is declared gone by the endpoint's process: posted and taken calls end, and the
    clients waiting for them are answered at once;
  - a call whose runner is gone is no longer counted as running, and no cancel signals it;
  - call blocks never disposed are freed when the library unloads (no opener is left who could
    reach them).
- **Not quiescent, not recovered**: what a dead provider had taken stays lent and quarantined,
  the session pinned, until the endpoint's owner proves it ended (`EpSessionGone(s, 1)`); while
  it is pinned the endpoint is not disposed and the library not unloaded; the reason says so.
  A running call refuses the expunge.
- **How the library learns**: task.resource's `TNA_REMOVED` hook (in both test images and in the
  m68k ROM), in the context of whoever removes the task, not under `Forbid()`, without waiting:
  it marks under `Forbid()` and signals the endpoint's process, which acts. Without the hook, or
  for a notice missed, the expunge asks `FindTaskByPID()` about every opener it knows. Identity by
  `GetETaskID()`, never by address.

## Not covered, said

- A program that ends without closing while the task that ran it lives on (a command in a shell):
  no task is removed, its opens and endpoints stay with a live task. The creator's last close
  catches a program that closes but forgets its endpoints.
- A plain tool's code unloaded while its endpoint still calls it: the creator must stop the
  endpoint first. Orphaning at its last close and at its task's end narrows the window, does not
  close it.
- A task removed from outside while it waits inside bsdsocket.library (a running call): the
  library marks the call, but AROSTCP keeps the dead task in its select lists. Not the library's
  to make safe; `lifetest` removes tasks only while they wait in `Wait()`.
- A task that crashes is suspended, not removed: nothing is told.

## Results

| | hosted, master `cf305037ad` | m68k, master |
|---|---|---|
| `lifetest`, 22 checks | PASS, first run | PASS |

`lifetest`: held only by its own open; an opener that ends without closing has its open taken
off; an endpoint whose creator ends stops and is freed, the reason saying "orphans" meanwhile;
one whose creator closes its last open is freed while the creator lives; a provider removed while
it holds a call: the client waiting is answered 503 in 25 ms (its timeout was 20 s), the session
stays pinned (why = openers + endpoints + pinned), the endpoint cannot be disposed until its owner
proves the end, then can; a call never disposed by a task that ended stays until the unload; at
the end only the test's open holds the library; closed, the library unloads with all that, loads
again fresh, unloads again.

### Regression of L1 to L4 with the L5 library (master, hosted and m68k)

`sesstest`, `calltest`, `lifetest`, `m1` and `m1lib` with `wire.py`, and the trial C, D, A
`--lib`: as before on both (m68k: the two bound failures of the wire checks, linked and library
alike). Two tests asserted what L5 changes on purpose and were brought to the L5 contract:
`libtest` (an opener that ends without closing: its open is now recovered and the library
unloads, where L1 kept the count) and `eptest` (closing the *last* open with an endpoint running
now lets go of it; the test keeps another open while it checks the refused expunge). Both pass
on hosted and m68k after the change.

### The memory that did not come back: explained

`lifetest` run several times in one boot (`life2.script`), free memory from before its first load
of the library to after its last unload:

| run in the boot | bytes |
|---|---|
| 1st | 72 544 (68 464 once the artefact below is removed) |
| 2nd, 3rd | 4 944 each |
| 4th to 6th, without the task removed from outside (`noremove`) | 4 096 each |
| after reading stdout's buffer into the first measurement: 2nd, 3rd | 816, 848 |
| the same, 4th to 6th, `noremove` | 16, −16, 0 |

- The first run's ~68 KB is first-use growth of the system (the TCP stack's steps, seen in every
  calls-only control); it does not come again.
- 4 096 bytes in every run was **stdout's buffer**, allocated by the test's first `printf` after the
  first reading and freed when the program ends, after the last: an artefact of the measurement.
  The same artefact explains the "4096 bytes once per program" of `provtest` on 2026-11-30.
- About 830 bytes per run come with the step that removes a provider's process from outside with
  `RemTask()`: a process removed so skips its own dos cleanup; that memory is exec's and dos's.
- Without that step, **the library keeps nothing**: −16 to 16 bytes, fragmentation.
