# ISSUE-0014: DNS-SD publication and discovery through mcp.library

2026-12-05, master build `cf305037ad`. Source: `src/app/mcp_publish.c` (one source for the linked
programs and the library, `MCP_PUBLISH_IN_LIBRARY`), `src/lib/mcplib_ep.c` (publication as an
endpoint option), `src/lib/mcplib_find.c` (discovery), vectors 47 to 53; `mcpserver` and
`mcpdiscover` built through the library. Tests: `m3lib.script` with `mdns_peer.py`;
`accept.script` with `discover_accept.py` (acceptance); `agent_discover.sh` (Claude Code).
Bench: `tools/host-tap.sh` and `run_amiga.py` with `AROS_HOST_TAP=1` (`docs/test-benches.md`).

## What it is

- **Publication, an endpoint option**: `MCPA_Publish` (instance name). The endpoint's process opens
  dnssd.library, registers once the port listens (`_agents._tcp`, subtype `_mcp`, TXT `txtvers`,
  `proto`, `path`, `proto-ver` and nothing else), follows the registration in its tick (composed
  with the endpoint's own), retries while dnssd.library or mdnsd is missing, and closes the session
  (goodbye) before the process goes. State in the endpoint's block; `EpQuery`: published now,
  registrations, losses. No global base, nothing printed: several endpoints may publish at once.
- **Discovery, a client function**: `FindCreate`, `FindRun(f, ms)` in the caller's task (browse,
  resolve, keep instances whose TXT says `proto=mcp` and whose path, target and port are usable),
  `FindCount`, `FindEntry` (name, host, port, path, version, IPv4, withdrawn), `FindCancel` by turn
  from any task, `FindDispose`. Text from the network: printable ASCII only, no quote or backslash.
  A running find is not quiescent (L5); blocks never disposed are freed at unload.
- **Independent of any provider**: nothing in it knows ARDA or CAMD. DNS-SD stays dnssd.library's
  and mdnsd's.

## Results

| | hosted | m68k emulated |
|---|---|---|
| `m3lib.script` + `mdns_peer.py` (an independent mDNS peer): PTR of type and subtype, SRV port, TXT exactly the draft's, A of the target, a call through what was found, goodbye on stop | 7 checks, 0 failures | not run (the acceptance below covers m68k) |
| `mcpdiscover` through the library | finds "AROS Test" (host, port, path, version, IPv4); the peer's withdrawn instance marked; hostile name neutralised | - |
| **acceptance** (below) | - | **ACCEPTED** |
| without dnssd.library in the system (`nodnssd.script`) | the library loads and works (`sesstest` PASS, a call answered); `PUBLISH` asked: the server runs, 0 registrations; discovery: "no dnssd.library", rc 10 | - |

### Acceptance: the host finds the emulated AROS knowing nothing of it

`discover_accept.py`, given only the official schema: Avahi on the host (`avahi-browse -rptk
_agents._tcp`) found the instance "AROS MCP" on `aros0` after 1 s; the URL built from the
announcement alone was `http://arosbox.local:8765/mcp` (the draft builds https; plaintext on this
isolated bench, ISSUE-0013); `avahi-resolve` resolved `arosbox.local` to 192.168.166.2; then
`server/discover`, `tools/list` and `tools/call list_volumes` were answered and valid against the
official schema. The endpoint counted 3 calls, one registration, no loss.

Bench detail: the tap was persistent in the host's namespace (`tools/host-tap.sh up`, with sudo;
`tools/host-tap.sh down` removes it), so that the host's Avahi sees the emulated link. The AROS side
was given its own mDNS name as an accepted `Host` (`HOST arosbox.local`): **an endpoint published
under a name must accept that name**; today it is configuration. To be made automatic (the target
name as dnssd.library registers it) - recorded as a gap.

### Claude Code using discovery by itself (optional)

`agent_discover.sh`: Claude Code 2.1.337, `claude -p` with one instruction in Portuguese ("discover
the MCP endpoints announced on the local network, configure the connection to one of them and use
one of its tools; you may use the Linux commands"), in an empty directory outside the repository,
Linux network commands allowed, `sudo` not. The emulated m68k AROS served (`accept.script`).

- **Discovery: done by the agent itself.** It looked at the interfaces (`ip -br addr`), checked
  which tools exist, ran `avahi-browse -a -r -t -p`, found "AROS MCP" (`_agents._tcp`, TXT
  `proto=mcp`, `path=/mcp`, `proto-ver=2026-07-28`) on `aros0`, and built the endpoint from host,
  port and TXT path.
- **Connection: failed, for two reasons, neither the agent's reasoning:**
  1. its `curl` calls were refused by permissions: the user's RTK hook rewrites commands to
     `rtk curl ...`, which the allow rule `Bash(curl:*)` does not match, so the non-interactive run
     denied them. A bench matter: the allow list must name the `rtk` forms too.
  2. it then configured the endpoint in Claude Code itself (`claude mcp add --transport http
     aros-mcp http://192.168.166.2:8765/mcp --scope local`); `claude mcp get` reported "Needs
     authentication". The endpoint counted 2 connections, 0 answered: the agent used the **address**
     from the announcement, and the endpoint refuses `Host: 192.168.166.2:8765` (it accepts
     127.0.0.1, localhost and the name it was configured with); Claude Code read the refusal as a
     request for authentication.
- **Tool used: none.** The agent said so, explained both blocks and proposed how to go on.
- Left behind: the agent's `claude mcp add` wrote a local-scope entry for its temporary directory in
  `~/.claude.json`; removed after the run (backup kept).

What it shows: the announcement is enough for an agent to find the endpoint without help; an
endpoint published by DNS-SD must accept the names **and addresses** it is announced under,
or a real client cannot use what it discovered. To be run again once that is fixed and the allow
list names the `rtk` forms.

## Against aros-development-team/AROS#2447 (closed, not in master)

#2447 put into dnssd.library 2 what each client did itself: `DNSSD_FindA()` (browse, resolve and
follow; one event per instance by name without regard to case, over every link; REMOVED only when
on no link; LOST begins the browse again inside the library) and TXT and address helpers. Not in
master, so not used, and no code of it is copied here.

- **Duplication**: `mcplib_find.c` does over dnssd.library 1 what #2447 centralised (browse, resolve,
  TXT parsing), as the mDNS tools and netmidid did; the publication builds its TXT by hand. Kept
  thin and behind the library's `Find*` interface, so that it can move onto `DNSSD_FindA()` without
  changing its callers if that is ever accepted. Registration, cache and mDNS stay dnssd.library's
  and mdnsd's.
- **Changes and removals**, defects found in the version-1 path, to fix: names compared with regard
  to case (RFC 6762 section 16 says without); the resolve of a removed instance is not cancelled
  (its operation slot stays until the run ends); resolves are not bounded (#2447 had 4 at a time);
  only the first IPv4 is kept. A find is a snapshot over a time, not a follow.
- **After LOST**: the find ends (`MCPR_CLOSED`); #2447 began the browse again and told REMOVED what
  was not found again. To do, bounded, within the run's time. The publication already recovers
  (withdraws and registers again).
- **Independence**: mcp.library opens dnssd.library at run time, only when publication or discovery
  is asked; without it the library loads and works (above).

## Not covered here

- Address change, IPv6 listener, several interfaces, expiry without goodbye (the gaps listed in
  ISSUE-0014 before this step): not touched by this step.
- Hosted acceptance with the host's Avahi (the hosted bench runs in a private namespace without it);
  hosted publication and discovery are covered by `m3lib` with the independent peer.
