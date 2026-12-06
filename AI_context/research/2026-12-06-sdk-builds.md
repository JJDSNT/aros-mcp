# Builds for several AROS SDKs: optional DNS-SD, runtime library, SDK stamp

Date: 2026-12-06. Prompted by a downstream user who builds `mcp.library`, `mcpserver` and
`mcpattach` with clang for two systems: a QEMU image (ABI v1, `tc_SpinLock` in `struct Task`) and a
native SMP kernel (built after upstream 21200a1a87, without it).

## Their report, checked against this repository

| Point | Here |
|---|---|
| Task layout: `tc_SpinLock` moves every `struct Process` field; the startup code reads `pr_CLI` | Our sources read only `tc_UserData`, which comes before it, and no `pr_*` field (`tc_SigAlloc` only in `tests/aros/starttest.c`). The startup code is the SDK's: one build per SDK. Not tested here: we have no SDK with `tc_SpinLock` and no native SMP machine. |
| x86_64 library base: r12 in older headers, the last C argument now | Our SDK (mcpmaster hosted) is base-last (`aros/x86_64/cpu.h`). Their check `objdump -d \| grep -c 'mov %rax,%r12'` must give 0 with clang. With gcc it gives 10, 11 and 1855 for `mcp.library`, `mcpserver` and `mcpattach`: gcc keeps call results in r12, which is callee-saved. So it is not a check for gcc builds. |
| No `dnssd/dnssd.h` in their QEMU SDK | Fixed: `AROS_NODNSSD=1` |
| `-lgcc` fixed | Fixed: `AROS_RTLIB` |
| Stamp the SDK into the version | Fixed: `MCP_BUILD`, from `tools/aros-build-id.sh` |
| Headless | Already there: `mcpattach NOGUI` |
| "Token auth" | Not done; the request is unclear (below) |

## What changed

- **`src/app/mcp_publish.c` and `src/lib/mcplib_find.c` with `MCP_NO_DNSSD`.**
  - The publication keeps its four functions. The endpoint runs and is never announced; the linked
    `mcpserver` says so once.
  - A find takes its turn and ends with `MCPR_NODNSSD`, or `MCPR_CANCELLED` when cancelled first,
    as when `dnssd.library` is missing at run time.
  - The start and end of a run were factored into `begin()` and `end()`, shared by both
    variants; nothing else in the run changed.
- **`tools/build-aros.sh`.**
  - `AROS_NODNSSD=1` defines `MCP_NO_DNSSD` and skips `mcpdiscover` and `pubtest`.
  - `AROS_RTLIB` replaces `-lgcc` (five lines).
  - `AROS_BUILD_ID` overrides the stamp. It is checked against `[A-Za-z0-9._/+-]`, because it is
    pasted into compiler flags.
- **`src/app/mcp_build.h`.** `MCP_VER()` appends `[MCP_BUILD]` to the `$VER` of `mcpserver`,
  `mcpcall`, `mcpdiscover`, `ardamcp` and `mcpattach`, and to `mcp.library`'s id string.
  `examples/opencode4aros/Makefile` passes the same stamp.

## Results

| Build or bench | Result |
|---|---|
| x86_64 (gcc 10.5, mcpmaster hosted SDK), default | Clean, no warning; stamp `x86_64-aros/task-nospinlock/base-last` |
| x86_64, `AROS_NODNSSD=1` | Clean; `mcp.library` and `mcpserver` contain no `dnssd.library` string |
| m68k (b35 gcc, mcpmaster m68k SDK), default and `AROS_NODNSSD=1` | Clean; stamp `m68k-aros/task-nospinlock/base-regs`; not run |
| Hosted AROS, `tests/aros/nodnssdbuild.script`, no-DNS-SD build through the library | `Version FULL` shows the stamps; `tools/call list_volumes` answered (rc 0); `PUBLISH ... PLAIN` registered nothing; a find ended with 12 (`MCPR_NODNSSD`) in 0 ms |
| Hosted AROS, `tests/aros/find.script`, default build (regression for `begin`/`end`) | 3 020, 1 060, 8 020, 4 040, 0 and 3 020 ms, the same outcomes as in [2026-12-05-dnssd-library.md](2026-12-05-dnssd-library.md) |
| `make -C examples/opencode4aros aros` | `mcpattach` stamped |
| `make test` | rc 0 |

## Open

- **"Token auth"** has two readings:
  1. **The bridge's credential to the engine.** It already comes from `ENV:OPENCODE_PASSWORD`. The
     engine's `auth_token` is the same password in base64. Its single-use ticket needs the
     password to be minted and lasts 60 s, so it helps only when another program mints it.
  2. **Authentication on our MCP endpoint (`mcpserver`).** There is none today: loopback by
     default, an explicit `LISTEN`, and exposure by name. This would be a new server feature.
     MCP's HTTP authorization is OAuth 2.1, so a static bearer token would be an extension, and it
     needs a decision record before any code.

  To be asked before anything is built.
- A run on a `tc_SpinLock` SDK and on the native SMP kernel: theirs to make, or ours with an SDK
  they share.
