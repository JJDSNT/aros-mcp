# Engineering patterns that may be reused

Patterns this project found or confirmed while building `mcp.library` (ISSUE-0012) and
its tests, written so that another AROS project, such as aros-agents, can read them without
reading this one. **They are notes, not an interface**: nothing here is to be linked,
included or depended on, and no project is asked to adopt them. What is MCP's stays out;
the principles of [operation-lifecycle.md](operation-lifecycle.md) are not repeated, only cited.

Each entry says what was done, why, what shows it here, and where it would not fit.

## Library shape

**A disk library without startup code or C library.** A romtag (`RTF_AUTOINIT`), a function
table and an init routine, linked `-nostartfiles -nostdlib` with `-lgcc` only; the loader
finds the romtag by scanning the segments (`rom/lddemon/lddemon.c`). The few C functions the
compiler and the code call (`memcpy`, `memset`, `strlen`, ...) are a page of loops, with
`memcpy` as exec's `CopyMem()`; build them with `-fno-tree-loop-distribute-patterns` or the
compiler turns them back into calls to themselves. The library opens `dos.library` and
`utility.library` itself and closes them on expunge.
*Why:* no per-task C state to set up at open, nothing to open per caller, and code that runs
in any task, including ones the library creates. *Shown:* L1 and L2 link with no undefined
symbol on x86_64 and m68k. *Not for:* code that needs stdio, locale or a heap of its own;
there, genmodule and the system C library are the ordinary way.

**Opens and holds are two counts.** `lib_OpenCnt` counts callers; a separate hold counts
what the library itself keeps alive (here: an endpoint not yet disposed, whoever created
it). Expunge is refused while either is non-zero and sets `LIBF_DELEXP`; the last close
finishes it. *Why:* a caller may close, or die, while something it started still runs code
of the library (principle 26). *Shown:* `eptest` closes the library with endpoints alive;
expunge is refused and reopening gives the same base. *Not for:* a library that starts
nothing that outlives a call.

**Abandoned is not the same as not quiescent.** Nothing in exec closes a library for a task that
ends. With task identity (`task.resource`'s `TNA_REMOVED` hook, as dnssd.library uses it, and
`FindTaskByPID()` as a fallback) the opens of a gone task can be taken off and what it made can be
stopped and freed; what is still out in an operation (a lent call of a provider that died) cannot,
and stays until its owner proves it. The hook only marks under `Forbid()` and signals; the owner
acts. Say why an expunge is refused. *Shown:* `lifetest`.

**Measure memory with the program's own allocations settled.** A test's first `printf` allocates
stdout's buffer, freed when the program ends: read before it, it shows as 4 096 bytes "lost" in
every run. Print once before the first reading; run twice in a boot to tell first-use growth of
the system from what is kept per run.

**Same source, linked or through the library.** The functions a client calls are vectors;
a private header maps the core's function names to vector calls when a macro is defined,
so the client's source does not change between the linked build and the library build.
*Why:* the comparison of the two (answers, sizes, latencies) needs no second program, and
the boundary is checked by the compiler, not by hand. *Shown:* `mcpserver` built both
ways passes the same 37 wire checks. *Not for:* a published API: the header is private and
the numbers change.

**TagItems to create, plain vectors after.** Creation takes a tag list with a default for
every bound; everything after takes an opaque handle. *Why:* creation is where options
grow; the rest stays small and cheap to call. Internal, revisable (ISSUE-0012, choice 4).

## Tasks and lifetime

**A process per instance owns what is per task.** bsdsocket.library's base is per task, so
the library creates a process for each instance and that process opens the socket library,
listens and starts the workers. The caller neither polls nor owns a socket. *Not a lasting
restriction:* the instance, its transport and its providers stay separate, so another
execution model can replace this one.

**Started is not running, made concrete.** The starter allocates a signal, records itself,
and waits under `Forbid()` until the state changes from "starting"; the process sets
"running" once it listens and its workers are up, or "stopped" with a reason, and signals
(principle 25). `Wait()` breaks the `Forbid()` while it sleeps, so no signal is lost
between the test and the wait.

**Leave under `Forbid()`.** A process that runs library code sets its final state and
signals with `Forbid()` held and returns; the system removes it before anyone else runs,
so whoever was waiting cannot unload the code under it. The same for workers.

**Wake by signal, not by callback.** A provider registers its task and signal mask; the library
signals it under `Forbid()` and never calls the provider's code, so code that is being unloaded
is never entered from outside. The registration is dropped when the provider's close completes.

**What outlives a loop must not call into it.** Sessions outlive the endpoint's loop; the
operations they call that would signal the loop's process (gone by then) are replaced by nothing,
under the lock, before that process leaves.

**Let in only your own identity, not what the network says it is.** An endpoint published by DNS-SD
accepts as `Host` the name and addresses it is announced under, but checks them against what the
machine itself says (its host name's first label + ".local", its interfaces' addresses) before
letting them in, takes them away when the registration is lost, and rebuilds them when the record
changes. A poisoned mDNS answer then cannot open the door to a name an attacker controls.

**Memory is one block per instance, sized at creation.** The library allocates the
instance's block from the profile and the counts asked for (tools, schema nodes), and
nothing later. What the system allocates on its own (processes, stacks, socket library,
timer requests) is the system's and is said to be so. *Shown:* an instance with the small
profile and one tool is 25 KB; the default profile 315 KB.

## Tests on AROS

**A memory check needs a control.** Free memory on a running system moves by itself:
in the first seconds after boot (about 1.1 MB on hosted), and when the TCP stack grows
(135 296 bytes, at the same round each run, with calls only). Measure what one unit takes;
compare against a control that does the same without the thing under test (a system
library loaded and unloaded; calls to an instance that is not created and freed); and
look for growth with rounds, not equality of two readings. *Shown:* `memloop`, `eptest`.

**Wait for the system to settle.** A test started right after boot measures the boot.

**Evaluate a test macro's condition once.** A `CHECK(expr)` that prints and counts must
store the result: ours evaluated it twice, ran two expunges and two processes, and failed
correct code.

**Make sure the other side can answer before measuring.** On the m68k bench the host could not
reach AROS for days while AROS itself worked and transmitted; tests run from inside AROS
passed, and a host peer that counted exceptions passed on silence. One valid transaction
before any experiment, and peers that fail when nothing answers (`docs/test-benches.md`).

**Do not wait for a process with `pgrep -f` on a word that is in your own command line.** The
waiting loop finds itself and never ends; `pkill -f` the same way kills itself.

**Write down what a result stands on.** Image, its source commit, compiler and SDK, and
whether anything else was running (leftover emulators distorted times here once). A result
without its environment is not one to compare with.

## Not established here

- Recovery of abandoned references (`task.resource`); the low-memory flush path on a
  library with holds.
- Whether one process per instance is the right model for many small instances.
- Anything about real hardware.
