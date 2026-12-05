---
id: ISSUE-0018
title: "ARDA as the first use case of mcp.library: diagnostics, then control"
status: backlog
priority: high
type: feature
owner: jaime
milestone: none
created_at: 2026-12-05
updated_at: 2026-12-05
blockers: [ISSUE-0012]
depends_on: [ISSUE-0012, ISSUE-0010]
---

# Why

The maintainer's proposal (2026-12-05): after L6 of ISSUE-0012, use ARDA as the first real
consumer of mcp.library, so that external agents can diagnose, and later control, a running
AROS. A real consumer is what ISSUE-0012 guideline 6 asks for before any ABI is judged.

**Not in the scope of L2 to L6.** Nothing here starts before L6 is done.

# What ARDA is (read 2026-12-05, upstream/master `cf305037ad`)

`developer/debug/arda`, in upstream since 2026-10-25 (agent 0.5, protocol `ARDA/1`): an agent
that runs inside AROS and answers a line protocol over TCP (`host/PROTOCOL.md`), with a Python
client for the development host (`host/aros_debug.py`). It is in both test images
(`SYS:Developer/Debug/ARDA`, hosted and m68k).

- Read-only by default: `SYSINFO`, `MEMORY`, `TASKS`, `LOG`, `NET ...`, `LIBS`, `DEVICES`,
  `RESOURCES`, `PORTS`, `SEMAPHORES`, `MODULES`, `SYMBOL`, `ADDRESS`, `STATUS`.
- `CONTROL` switch: `PUT`/`GET`, `DIR`/`DELETE`/`MKDIR`, `SETENV`/`GETENV`, `RUN`/`JOBS`/`WAIT`,
  `REBOOT`, and `PEEK`, `STACK`, `BREAK`, `BACKTRACE`.
- Port 7777 on 127.0.0.1 by default; **no authentication**; up to four clients, commands one at
  a time; request line 256 bytes, printable ASCII; responses up to 64 KiB, `END TRUNCATED` past it;
  `KEY=VALUE` records, unknown keys to be ignored.

# Proposal

Three parts, each owned by one party:

| Part | Owns | Knows MCP? |
|---|---|---|
| ARDA (upstream, unchanged) | the semantics: what is diagnosed and how | no |
| ARDA client (new, C, native) | the protocol: connect, send a command, read OK/ERR/multi-line, parse records, bounded and cancellable | **no** |
| ARDA provider (new) | the mapping: a fixed list of ARDA commands to MCP tools, schemas, structured results | yes |

The endpoint is mcp.library's (ISSUE-0012). The provider runs on AROS next to ARDA, and ARDA
stays bound to 127.0.0.1: the MCP endpoint, with its policy, is the only door from outside.

## Independence of the client

- Its own directory and header, no include of `src/core` or `src/lib`, no MCP word in its API;
  checked mechanically (a build of it alone, and `nm` showing no `mcp_` symbol).
- Written from `PROTOCOL.md`, not copied from ARDA's sources; MIT as this project.
- Usable by any AROS program, aros-agents included, without mcp.library. **No dependency is
  created**: aros-mcp does not depend on aros-agents, and aros-agents is asked for nothing.
- Bounded: a caller's buffer for each answer, a deadline, cancellation by closing the socket
  (as `mcp_call`), no allocation after it is set up.

## Phases

| Phase | Content | Exposed by default |
|---|---|---|
| P0 | the client alone; tests against recorded transcripts and against ARDA on hosted and m68k | - |
| P1 | diagnostics that ARDA serves without `CONTROL`: `VERSION`, `STATUS`, `SYSINFO`, `MEMORY`, `TASKS [filter]`, `LOG STATUS`, `LOG READ`, `NET STATUS/INTERFACES/ROUTES/ARP/STATS`, `LIBS`, `DEVICES`, `RESOURCES`, `PORTS`, `SEMAPHORES`, `MODULES`, `SYMBOL`, `ADDRESS` | no; each tool named to be exposed, as now |
| P2 | diagnostics that need `CONTROL` because they read arbitrary memory or a task's stack: `PEEK`, `STACK`, `BACKTRACE` | no |
| P3 | control, one tool per operation, each off by default: `LOG CLEAR`, `GETENV`/`SETENV`, `BREAK`, `GET`, then `PUT`/`DELETE`/`MKDIR` under a path allowlist, `REBOOT` | no |

`RUN` is **never** offered as a generic command: AGENTS.md forbids arbitrary shell
execution by default. At most, later, named commands fixed in the configuration. `WAIT` is
never offered: it stops ARDA serving anyone else for up to 600 s.

## Security, before P2 and P3

- ARDA in `CONTROL` mode gives control to **anything that reaches its port**, local AROS
  programs included; AROS has no isolation between programs. Exposing control through MCP adds
  a door; it does not close that one. To be said wherever the provider is described.
- Off a trusted bench, nothing beyond P1 without authentication and TLS (ISSUE-0013) and the
  MUSTs of ISSUE-0010.
- Argument validation in the client: no CR or LF (a newline would send a second command:
  injection), printable ASCII only, the 256-byte line bound, numbers in their ranges.
- What comes back is untrusted text (task names, log entries, file contents) that an agent
  will read: delivered as data in `structuredContent`, never as instructions, with
  truncation reported.
- Destructive tools carry `destructiveHint`, are never `readOnlyHint`, and are refused unless
  exposed by name; `REBOOT` at least needs a confirmation argument the agent must pass explicitly.

## Alternatives considered

- **Host-side MCP server over `aros_debug.py`** (Python, outside AROS): quick, but does not use
  mcp.library and is not AROS's own; kept as a **test oracle**, comparing its answers with
  the provider's.
- **Provider reading the system directly** (as ARDA does): duplicates ARDA and takes the
  semantics from its owner. Rejected (AGENTS.md: preserve native ownership).
- **Changing ARDA** (authentication, a machine-readable command list, JSON): not now. Gaps found
  are written down as possible upstream proposals, to be coordinated, not made.

# Open questions

1. Model C (provider in its own task, deferred answers: ARDA I/O is network-bound and serial) or
   D (a module in the endpoint)? To be measured, as ADR 011 asks; no preference assumed.
2. Who starts ARDA? Proposed: not the provider; it reports ARDA absent as an error.
3. One ARDA connection per call or a kept one? ARDA drops idle clients after 60 s and caps at four.
4. Should the client one day live in upstream next to ARDA? A proposal to make later, if it proves useful.
5. Stability of `ARDA/1`: young (October to November 2026); new keys are compatible by its rules,
   changed shapes would bump the protocol. Transcript tests catch both.

# Success / failure criterion

- Success: P1's tools answer through mcp.library on hosted and m68k, the same facts as
  `aros_debug.py`; the client builds and runs without anything of MCP; no upstream change.
- Failure: the client needs MCP types; any control tool on by default; any generic `RUN`.

# Log

- 2026-12-05: proposed by the maintainer; recorded. Waits for L6 of ISSUE-0012.
