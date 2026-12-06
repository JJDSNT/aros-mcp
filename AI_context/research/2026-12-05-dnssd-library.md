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
`tools/host-tap.sh down` removes it), so that the host's Avahi sees the emulated link. In the first
run the AROS side was given its mDNS name as an accepted `Host` (`HOST arosbox.local`).

**Second run, without `HOST`** (after the change below): all the steps above passed again, and the
endpoint accepted by itself `Host` = the announced address (HTTP 200) while it refused
`Host: rebind.example:8765` (HTTP 403).

### The published name and addresses accepted as Host, by themselves, and only they

After every confirmed registration the publication resolves **its own instance** and keeps following
that one record (not a discovery: nothing else is followed). Each RESOLVED rebuilds the dynamic part
of the endpoint's `Host` allowlist, and **mDNS answers are not trusted for it**:

- a name is let in only if it is this machine's mDNS name: the first label of `gethostname()` and
  ".local", without regard to case, as mdnsd makes it (`mdnsHostFqdn()`); the stack says
  `arosbox.arosnet`, mdnsd answers as `arosbox.local`;
- an address only if it is one of this machine's interfaces' IPv4 addresses (`SIOCGIFCONF`), and
  only for the endpoint's own port;
- anything else is counted (`EpQuery MCPE_HOST_REFUSED`) and not let in.

Revocation: the dynamic entries are taken away when the registration is lost and when the
publication stops, and replaced at every RESOLVED; mdnsd rescans the interfaces every 3 s and
announces again, so an address added or taken away is let in or refused within seconds; every minute
the follow is begun again as a safety net. One follow at a time: a new one cancels the old one;
it goes with the session on loss and stop. IPv6 literals in `Host` are not added yet (their forms
with zones vary).

**Limitation, kept on purpose**: when mdnsd renames the host after a conflict ("arosbox-2.local"),
that name is not this machine's name as the stack knows it and stays refused; only the validated
local addresses are let in then.

| Test (hosted) | Result |
|---|---|
| `rebind.script` + `host_rebind.py`: mDNS poisoned all along (the instance said to be on `linuxpeer.local`, `arosbox.local` said to be the host's address) | own name and own address let in; forged name, forged address and an unrelated name refused (403); registration lost: name and address refused at once; registered again: own address let in after 6 s; the original name refused afterwards because the poisoning made mdnsd rename the host (the limitation above); 0 failures. Server: 3 registrations, 1 loss, 2 announced names refused, 3 own follows begun, **0 still open after stop** |
| `iface.script` + `host_iface.py`: an address added to `eth0` with `ifconfig ... alias`, then taken away | refused before; let in **6.0 s** after it was added; refused again at the first try after it was taken away; the first address let in throughout; 1 follow begun, 0 open after stop |

### Discovery keeps to its time and is cancelled at once (`find.script`, `findtest.c`, hosted)

| Case | Asked | Took | Outcome |
|---|---|---|---|
| mdnsd there | 3 000 ms | 3 000 | found 1 |
| cancelled from another task, mdnsd there | 30 000, cancel at 1 000 | 1 000 | cancelled |
| mdnsd taken away 2 s into the find; tries again once a second | 8 000 | 8 000 | closed (the time ran out with mdnsd away), found 1 |
| mdnsd back, a find begun, mdnsd taken away at 2 s, cancel at 4 s (during the waits between tries) | 30 000 | 4 040 | cancelled: **within 40 ms** |
| mdnsd away when the find begins | 4 000 | 0 | no dnssd, said at once |

The time given is kept by the clock (a DateStamp at the start), not by counted waits: the first
version took 8 360 ms for 8 000. Two scripting mistakes on the way (the mdnsd the script restarts is
not the service "mdns" for `Status`) meant the cancel during the waits was not exercised at first;
corrected before the result above.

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
or a real client cannot use what it discovered.

**Second run** (the endpoint accepting what it is announced under; the allow list naming the `rtk`
forms; the same instruction, a new empty directory): **done end to end.** The agent ran
`avahi-browse -a -r -t -p`, found "AROS MCP", built `http://192.168.166.2:8765/mcp`, and with `curl`
learned protocol 2026-07-28 from the server's own error answers (`initialize` is not supported,
-32020; `Mcp-Method` missing; `_meta.protocolVersion` missing), then `tools/list` (one tool,
`list_volumes`, read-only) and `tools/call list_volumes`: "RAM Disk" and "System", mounted. The
endpoint counted 5 calls accepted and 5 done. The agent did not configure the endpoint in Claude
Code this time and noted, rightly, that it had not checked whether Claude Code's own MCP client
speaks revision 2026-07-28 (no `initialize`): **not tested here**; recorded as an open question.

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
- **Changes and removals**, defects found in the version-1 path, **fixed**: names compared without
  regard to case (RFC 6762 section 16); each instance resolved once, at most 4 at a time, its resolve
  cancelled when answered or when the instance goes; up to 4 addresses kept, IPv4 first. A find stays
  a snapshot over a time, not a follow.
- **After LOST, or mdnsd begun again**: **fixed**: the browse begins again within the time left (at
  most 3 times; a session that cannot be opened while mdnsd is away is tried again once a second)
  and what is not found again is said removed. `m3blib.script`: a find of 12 s across a restart of
  mdnsd ends with the instance present, as a find after it (the first version of this fix spent its
  three restarts at once while mdnsd was away and said the instance removed; seen and corrected).
  The publication recovers too: 2 registrations, 1 loss across the restart.
- **Independence**: mcp.library opens dnssd.library at run time, only when publication or discovery
  is asked; without it the library loads and works (above).

## Not covered here

- Address change, IPv6 listener, several interfaces, expiry without goodbye (the gaps listed in
  ISSUE-0014 before this step): not touched by this step.
- Hosted acceptance with the host's Avahi (the hosted bench runs in a private namespace without it);
  hosted publication and discovery are covered by `m3lib` with the independent peer.
