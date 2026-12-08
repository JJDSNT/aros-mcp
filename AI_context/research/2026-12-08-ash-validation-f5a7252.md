# Follow-up on Ash's f5a7252 validation

2026-12-08 · Source investigation · Ash's reported environment was QEMU x86_64,
Clang, the bench's own SDK and OpenCode v2.4.5. The two observations below are
from the maintainer's handoff. The full follow-up log, exact command line, SDK
build ID and Clang diagnostic text were unavailable. The archived independent
report for `410340a` is a different run.
[Earlier report](2026-12-07-ash-validation-410340a.md) · [Earlier correction](../issues/ISSUE-0029.md)

## The optional parse output reaches an unconditional argument

In `src/net/mcp_call.c` at `f5a7252`, `ensure()` declares `int rc, kind, node;`.
Line 162 conditionally calls `mcp_rx_answer()`. When `exchange()` returns
`MCP_CALL_PROTOCOL`, that call is skipped. Even when it returns `MCP_CALL_OK`,
`mcp_rx_answer()` assigns `*node` on result/error only, with early invalid returns.
Line 163 passes `node` by value in both cases. `mcp_client_probe()` only uses it
internally when kind is result/error, but the caller still evaluates an
indeterminate `int`. This is a genuine control-flow defect in the shared client.
It can affect first automatic HTTP negotiation in the native library and linked
client, including hub clients, on invalid/non-MCP replies. The fixed-era path
skips this probe. The legacy initialize check in the same routine short-circuits
before reading a missing result node. `lookup()` already uses a `-1` sentinel.

At `63b2f13`, the ISSUE-0004 follow-up changed `mcp_client_probe()` to require a
DiscoverResult naming the modern version. It did not change this argument path.
No existing tracker entry for this observation surfaced in the local issues and
history or repository GitHub issue search. GCC 13.3.0 on the investigation host
accepted the following compile without a warning. Clang was unavailable locally.
No conclusion about Clang's exact output follows from the GCC run.

```sh
rtk proxy gcc -std=c99 -O2 -Wall -Wextra -Wmaybe-uninitialized -c src/net/mcp_call.c -o /tmp/aros-mcp-call-audit.o
```

Proposed independent fix: give the optional node an invalid sentinel or set it
on every relevant path before passing it. Cover non-JSON 4xx, malformed or mismatched
answer after HTTP success, valid error and valid DiscoverResult. Assert the pinned
fallback and outcome for each fixture, with no unintended requested invocation.
Run the compiler warning gate on the independent Clang SDK.
[Correction tracker](../issues/ISSUE-0032.md)

## Shell observes an allocated signal after mcpattach returns

In the reviewed AROS tree, Shell reports differences in its own `tc_SigAlloc`
around `RunCommand`, then frees unexpected allocated bits. `0x10000` is bit 16,
an allocation mask, not a subsystem identifier or evidence of a pending signal.
`AllocSignal(-1)` picks the lowest available bit. The warning principally
narrows attribution to code allocating on the command task. Match Ash's Shell
implementation before generalizing.

- The normal `mcpattach` exit calls `oca_front_stop`, which waits for the
  front to stop and releases its two owner signals. It drains/aborts the timer
  request, closes the device, deletes the request and deletes the port on the
  owner. `DeleteMsgPort` frees its signal. The main task opens `mcp.library`
  but remote call execution and its `plat` signals belong to the bridge/runner
  tasks. Static trace found no unpaired explicit allocation in the normal
  SECONDS branch. The front wake/join ordering still belongs in native tests.
- A concrete leak path exists if the invocation used `PAIR`. Before creating the
  timer port, the command task runs `oca_link_pair` and `curl_easy_perform`.
  The pinned contrib libcurl opens a per-task bsdsocket base on first socket
  use and closes it through the key destructor `aros_socket_free`. In the
  pinned OpenCode4Aros 1.0.0 source, `oc_aros_tls.c` provides the key shim and
  invokes destructors via `oc_aros_tls_task_exit()`. The regular `oc_sys.c`
  worker wrapper calls it on that worker. The command task's `mcpattach` exit
  does not call it. The shim's separate OpenSSL `SocketBase` has an INIT/EXIT
  pair and is a distinct ownership path. AROSTCP `openSleepTimer` allocates the
  per-base timer port. If the command-task curl slot survives return, its
  base and timer signal can survive with it. Matching the reported bit requires
  tracing allocation order and any sharing or reference counts in Ash's stack.
  `curl_easy_cleanup` releases the easy handle. It cannot substitute for the
  task key destructor in this shim.
- Inspect the initial program's protection and version, whether PAIR ran or
  an existing token was used, and whether the GUI was enabled. The pairing
  path is a source-supported defect candidate. The report as supplied does
  not establish the precise producer of the observed bit. A TOKENFILE-only
  run may take a different path. Other candidates include GUI and runtime
  startup/exit code, or a dependency acquired in `oca_link_global`.
- A separate initialization bug is visible in the same application. If
  `CreateIORequest` succeeds and `OpenDevice` fails, the startup path nulls
  `treq` and loses the allocation before `out`. The code also uses one pointer
  for allocated/opened/submitted state. Track and unwind those states explicitly.
  The timer port still has a deletion path. This finding does not explain a
  successful startup followed by normal SECONDS exit.

Proposed independent correction: reproduce with Ash's binary inputs, then
trace before and after command startup, curl global initialization and PAIR,
timer/front creation, front join, native cleanup and CRT exit. Record actual
bit, owner, acquisition site, release site and live base refcount. Run NOGUI
and GUI, PAIR versus TOKENFILE reuse, SECONDS versus Ctrl-C, and inject startup
failures. If the pairing path reproduces, pair the task TLS teardown on the
same task on all exits after use, or move the transaction onto a joined port
worker whose existing teardown runs. Coordinate changes with OpenCode4Aros
and audit curl-global cleanup independently. Verify a flat Shell mask and
resource counts over repeated runs, pairing and reuse still work, and refusal
exit codes remain intact. If it persists without pairing, continue tracing
the command-task allocation rather than assigning the leak to mcp.library.
[Correction tracker](../issues/ISSUE-0033.md)

The pinned external inputs were inspected read-only with SHA-256 values matching
`examples/opencode4aros/deps/deps.sh`. The reviewed AROS files were
`workbench/c/Shell/Shell.c`, `rom/exec/{allocsignal,deletemsgport,freesignal}.c`,
and `workbench/network/stacks/AROSTCP/bsdsocket/api/amiga_api.c` at
`cf305037adbc34dbe47cc1777f2a560eda58232d`. No native reproduction or new
compatibility result was obtained in this investigation.
[Contrib curl patch](https://github.com/aros-development-team/contrib/blob/5783e056d45e3c8ba0409b551c56667098c58b07/development/libs/curl/curl-8.21.0-aros.diff) · [Port source release](https://github.com/Ashahell/Opencode4Aros/releases/tag/v1.0.0) · [Example build](../../examples/opencode4aros/Makefile) · [Example teardown](../../examples/opencode4aros/server/mcpattach.c)

## Implementation and validation follow-up (2026-12-08)

The historical source investigation above preceded the fixes. ISSUE-0032 now
initializes the optional node to `-1`. `make test-era` passed with the existing
plain HTTP refusal and valid result/error fixtures plus the new wrong-ID answer.
The native project GCC builds passed on hosted and m68k. Repeating the original
diagnostic on Ash's independent Clang/SDK remains open.

For ISSUE-0033, the command task now explicitly invokes the port TLS destructor
path after PAIR's libcurl easy handle is closed, on success or failure. The
timer exit remembers allocation, open and pending-I/O states independently.
The SECONDS budget is read before dependency calls and uses monotonic time.

- Hosted AROS `cf305037ad`, x86_64-aros GCC 10.5.0, task-nospinlock/base-last,
  OpenCode4Aros 1.0.0, contrib curl 8.21.0 and OpenCode engine v2.4.5. Reuse
  `tests/aros/ocauth.script` and `tests/opencode/run_aros_host.sh` with
  `CHECK=aros_auth_check.py ATTACH_LIFETIME=1` and the normal certificate inputs
  documented in [test benches](../../docs/test-benches.md). This exercises
  the command directly with SECONDS, both after PAIR and after TOKENFILE reuse,
  and captures the calling Shell and command-specific output.
- Build the failure binary with `-DMCPATTACH_TEST_TIMER_OPEN_FAILURE` and
  stage it as `mcpattach-timer-fail` alongside the normal binary. It exercises
  the real invalid-unit failure after message port and request allocation.
  Set `ATTACH_TIMER_FAIL=1`. The full fixed run gave **26 passed, 0 failed**.
  The injected failure emitted its expected diagnostic and returned 20 before
  starting the bridge. The normal SECONDS commands returned 0.
- A matched negative control removed only the single
  `oc_aros_tls_task_exit()` call after PAIR, retaining the same command syntax
  and timer changes. Both the normal paired SECONDS command and the refused
  code printed **`'C:mcpattach' returned with unfreed signal 0x10000`**.
  The TOKENFILE-only command did not leak a signal. Applying the tightened
  diagnostic oracle to both run directories detects the control and clears the
  fixed run. Shell diagnostics were sometimes in command redirection output,
  so the oracle collects both streams.
- An earlier fixture with a long PAIR invocation left SECONDS unobserved,
  while TOKENFILE reuse exited normally. The final fixture identifies the
  parsed limit in the bridge log and gives the SECONDS keyword earlier on a
  shorter command line. The measured before/after feeds use this same fixture.

This identifies the command-task PAIR libcurl/bsdsocket lifetime as a reproducible
source of the exact warning on the project image. The AROS stack supplies the
timer-port signal and closing the curl task's socket base releases it. The
original independent QEMU lane, GUI variations and a long campaign of repeated
failure injections remain open. No bridge-specific runtime entered mcp.library.
[Sanitized evidence](logs/2026-12-08-async/attach-lifetime.txt)
