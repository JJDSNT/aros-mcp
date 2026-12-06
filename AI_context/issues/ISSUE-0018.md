---
id: ISSUE-0018
title: "ARDA as the first use case of mcp.library: diagnostics, then control"
status: done
priority: high
type: feature
owner: jaime
milestone: none
created_at: 2026-12-05
updated_at: 2026-12-06
blockers: []
depends_on: [ISSUE-0012, ISSUE-0010, ISSUE-0013, ISSUE-0014]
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
| P1 | diagnostics that ARDA serves without `CONTROL` (see "Read-only is not harmless"): `VERSION`, `STATUS`, `SYSINFO`, `MEMORY`, `TASKS [filter]`, `LOG STATUS`, `LOG READ`, `NET STATUS/INTERFACES/ROUTES/ARP/STATS`, `LIBS`, `DEVICES`, `RESOURCES`, `PORTS`, `SEMAPHORES`, `MODULES`, `SYMBOL`, `ADDRESS` | no; each tool named to be exposed, as now |
| P1b | publication and discovery of the endpoint by DNS-SD (section below) | never published by default |
| P2 | diagnostics that need `CONTROL` because they read arbitrary memory or a task's stack: `PEEK`, `STACK`, `BACKTRACE` | no |
| P3 | control, one tool per operation, each off by default: `LOG CLEAR`, `GETENV`/`SETENV`, `BREAK`, `GET`, then `PUT`/`DELETE`/`MKDIR` under a path allowlist, `REBOOT` | no |

`RUN` is **never** offered as a generic command: AGENTS.md forbids arbitrary shell
execution by default. At most, later, named commands fixed in the configuration. `WAIT` is
never offered: it stops ARDA serving anyone else for up to 600 s.

## Read-only is not harmless

Read-only means nothing changes on the system; it does not mean that nothing is revealed.
P1's answers are a description of the machine for whoever can call:

| Tools | What they can reveal |
|---|---|
| `SYSINFO`, `VERSION`, `STATUS`, `LIBS`, `DEVICES`, `RESOURCES` | exact versions and builds: what known flaws apply |
| `TASKS`, `PORTS`, `SEMAPHORES` | what runs and who uses it; task names may carry user data |
| `LOG READ` | whatever programs wrote to the log: paths, names, at worst credentials |
| `NET STATUS/INTERFACES/ROUTES/ARP` | addresses, hardware addresses, the neighbours on the link, DNS servers |
| `MODULES`, `SYMBOL`, `ADDRESS` | where code is in memory, which helps an attack on another way in |

So, in P1 already: every tool off unless exposed by name (as now), each tool classed by what it
reveals (low: `VERSION`, `PING`; network topology; system detail; logs), the classes written in
the tool's description, and the classes beyond "low" kept to loopback until authentication
exists (ISSUE-0013). Results bounded (`TASKS` filter, `LOG READ` count) and no field added
that ARDA does not send. A log entry is never echoed into a tool's description or an error.

## Publication and discovery by DNS-SD (integration scenario)

The scenario that ties the pieces together: the ARDA provider's endpoint is published by
mDNS/DNS-SD as M3 already does for `mcpserver` (`_agents._tcp`, subtype `_mcp`,
draft-jakab-dawn-agent-discovery-mdns-01), and an external agent finds it, reads its tool list
and calls a diagnostic. It exercises mcp.library, the provider, publication and discovery at
once, which no test does today.

Prerequisites and articulation:

- **Publication through mcp.library first.** Today `PUBLISH` is refused in the library build
  (`mcp_publish.c` keeps a global base). The generic mechanism, publication as an endpoint
  option and discovery as a client function, independent of any provider, is recorded in
  **ISSUE-0014** as a step after L6. This issue only uses it: the ARDA provider is its first
  concrete case and adds nothing ARDA-specific to it.
- **ISSUE-0013 (TLS).** The draft builds an https URL; a plain-HTTP endpoint advertised on a
  network is a bench feature only. Publishing a **diagnostic** endpoint also tells everyone on
  the link that the machine can be examined: so it is never published by default, and
  published beyond the bench only once TLS and authentication exist. ISSUE-0013's failure
  criterion (plaintext advertised by default) applies as is.
- **ISSUE-0014 (DNS-SD gaps).** A stale record would lead agents to a machine whose address
  changed or whose ARDA is gone; address change, IPv6 (AAAA advertised while the listener is
  IPv4), several interfaces and expiry without goodbye must be settled for this scenario to be
  more than a demonstration. The provider withdraws the publication when ARDA becomes
  unreachable, rather than advertising tools that all fail.
- **What the TXT record says**: only what the draft requires (`txtvers`, `proto`, `path`,
  `proto-ver`); not "diagnostics", not the AROS version, not the tool list. Discovery tells
  where to ask; the list is given to whoever may ask.
- Discovery from the AROS side (`mcpdiscover`) and from a host agent (Avahi or any DNS-SD
  browser) both tested, hosted first.

Placed as **P1b**, after P1 works on loopback, and gated by the conditions above.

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
  `aros_debug.py`; the client builds and runs without anything of MCP; no upstream change;
  an external agent discovers the endpoint by DNS-SD and calls a diagnostic (P1b, bench).
- Failure: the client needs MCP types; any control tool on by default; any generic `RUN`;
  a diagnostic endpoint published by default, or in plaintext beyond the bench; a stale
  record left advertised.

# Log

- 2026-12-05: proposed by the maintainer; recorded. Waits for L6 of ISSUE-0012.
- 2026-12-05: added at the maintainer's request: publication and discovery by DNS-SD as an
  integration scenario (P1b), with ISSUE-0013 and ISSUE-0014; read-only answers classed by
  what they reveal. Still after L6.
- 2026-12-05: the publication mechanism itself moved to ISSUE-0014 (generic, after L6); here only its use.
- 2026-12-05: begun after ISSUE-0012 (review) and ISSUE-0014 (done). **P0 done**: the ARDA client,
  independent of MCP (checked mechanically), tested on the host and against ARDA on hosted and m68k.
  [Evidence](../research/2026-12-05-arda.md). Next: P1, the provider of the read-only diagnostics.
- 2026-12-05: **P1 and P1b done**: `ardamcp`, the read-only diagnostics as tools through mcp.library,
  17 checks on hosted and m68k; the ARDA endpoint found by DNS-SD from the host knowing nothing of the
  AROS, and used (m68k). The maintainer: P2 and P3 do not wait for TLS to be built on the bench; use
  off a trusted bench still needs authentication and TLS.
- 2026-12-05: **P2 and P3 built and tested on the bench** (hosted and m68k, 35 checks each): memory
  reading (PEEK, STACK, BACKTRACE) and control (GETENV, SETENV, LOG CLEAR, BREAK, DIR, GET, PUT,
  DELETE, MKDIR, REBOOT with confirmation), each off unless exposed, destructiveHint said, paths
  only under ALLOW prefixes; RUN, JOBS and WAIT never offered. Open: authentication and TLS before
  any use off a trusted bench (ISSUE-0013, ISSUE-0010); the real reboot not exercised; STACK by a
  CLI's command name refused by ARDA (by address works); Claude Code diagnosing through the ARDA
  endpoint (optional).
- 2026-12-06: **done.** Claude Code found the ARDA endpoint by DNS-SD knowing nothing of it, learned
  the protocol from the server's errors, called all 17 read-only diagnostics on the emulated m68k
  and wrote a real diagnosis of the system, separating observation from inference; its first risk
  was the endpoint's lack of authentication and TLS. Limitations kept: no authentication and
  plaintext (ISSUE-0013, ISSUE-0010) before any use off a trusted bench, above all of P2 and P3;
  control mode of ARDA itself has no authentication and local programs reach it; the real REBOOT
  not exercised; STACK by a CLI's command name refused by ARDA; `ardamcp` keeps its answers within
  4 096 JSON nodes and 128 KB (a larger system would need paging); the anomalies the agent
  reported are leads, unverified. P2 and P3 stay off unless exposed by name.
