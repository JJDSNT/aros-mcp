---
id: ISSUE-0024
title: "OpenCode pilot phase 2: AROS as an MCP client front end for the engine (O6 to O10)"
status: done
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-06
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0023, ISSUE-0014]
---

# Why

Phase 2 explores mcp.library's client role for the engine, alongside the server role of phase 1.
It does not replace the engine's own remote MCP client, OAuth or configuration.

# What

- **O6:** discovery of MCP servers by DNS-SD through mcp.library (`McpFind`).
- **O7:** one list in Zune of the servers the engine knows (`GET /api/mcp`) and those AROS
  discovers, with their origins kept distinct.
- **O8:** connecting, disconnecting and managing native servers. Two ways:
  - directly, through the engine's runtime routes (`PUT`, `connect`, `disconnect` and `DELETE`
    under `/api/experimental/mcp/{name}`);
  - bridged.
- **O9:** the engine using tools of remote MCP servers through mcp.library. The bridge, built in
  phase 1, is generalized to N servers.
- **O10:** validation of both directions: TLS, dual-era, discovery, cancellation, connection
  recovery.

# Contracts and assessment

See the [O3 to O5 note, phase 2](../research/2026-12-06-opencode-o3-o5.md#phase-2-o6-to-o10-feasibility-and-contracts).
In short:

- **Two paths, chosen by reachability, never both for one server by default.** In the direct path
  the engine dials the server. In the bridged path only AROS reaches it, or TLS is verified with
  AROS's trust store.
- **Ownership.** DNS-SD, TCP/IP and TLS keep their native owners. WebSocket belongs to
  aros-websockets once it exists. mcp.library learns nothing of OpenCode.
- **Runtime additions are re-applied by the front end.** The engine keeps them only until it
  restarts.
- **The O3 call semantics hold** for every bridged server.
- **Only tools are proxied.**

# Risks and open questions

- **Upstream routes.** The engine's routes are experimental; the work is pinned to v2.4.5.
- **Memory.** About 1.2 MB per bridge as built, too much for several attachments on m68k.
  Attachments should share workers.
- **Identity across sources.** The proposal is a normalized URL, with names that may collide.
- **Discovery changes.** Polling at first; whether `McpFind` needs a change-notification form is
  an ABI question.
- **Reachability.** mDNS names resolved by AROS may not resolve on the engine's host.
- **Authentication.** Tickets instead of Basic.
- **Upstream legacy servers.** Their cancellation semantics vary, and the effect is reported as
  unknown.

# Order

1. O6 and O7 first: read-only.
2. O8(a), mostly proven by O4.
3. O8(b) and O9 as one piece of work.
4. O10 last, with benches growing at each step.

Nothing here waits for aros-websockets or for the TLS consolidation.

# Maintainer's decisions (2026-12-06)

Phase 2 approved, steps in sequence, each validated and reported before the next; O6 first.

1. DNS-SD follows the draft: a discovered endpoint is https. Plaintext endpoints only by manual
   configuration, in a lab.
2. The app's "MCP servers" list is extended (through `patches/`).
3. The front end's settings persist in `ENVARC:`, without secrets.
4. `McpFind` is polled periodically; no change-notification ABI.
5. Bounds: 32 discovery entries; 4 bridged servers by default, configurable up to 8.
6. O9: mcp.library stays the generic infrastructure for consuming remote capabilities; reusable
   function goes there or in generic modules, not into the OpenCode bridge. OpenCode4Aros stays a
   reference implementation.
7. m68k: discovery and memory measurement only; the entropy investigation is not resumed here.

# Updated plan after O5.1 (2026-12-06, approved with the decisions above)

Nothing starts before the maintainer approves this plan. It revises the assessment above with
what phase 1 and O5.1 settled.

## What changed since the assessment

- **Authentication is settled** (ADR 015):
  - the engine's link uses pairing instead of the password (no tickets);
  - a native or remote endpoint may require a Bearer token over TLS; the engine sends one from
    `headers`, and mcp.library from `MCPC_AuthToken`;
  - a 401 stops that connection, never retried.
- **WSS on the engine leg works** behind a TLS front (curl verifying a CA). The engine itself
  serves plain HTTP.
- **The bridge's layers are proven** (`oca_core`, `oca_bridge`, the callers, `oca_link`,
  `oca_front`), in `mcpattach` and in the port's app, headless or windowed.
- **Small HTTP requests to the engine** can use the libcurl already linked (as `oca_link_pair`
  does). The earlier plan to extend `oc_ws` is not needed.
- **Discovery facts checked in the code:**
  - the publisher registers `_agents._tcp` with subtype `_mcp` and TXT `proto=mcp`, `path`,
    `proto-ver` (draft-jakab-dawn-agent-discovery-mdns-01), not `_mcp._tcp`;
  - `McpFound` has no TLS field, and `mcpdiscover` prints every URL as `https://`. Under the
    draft that is right, but an endpoint announced with `PLAIN` (lab) cannot be told apart.
- **m68k:** no WebSocket without entropy, so no engine leg there. Phase 2 on m68k is limited to
  discovery and memory measurement until the entropy front delivers.

## Principles (unchanged, restated)

- Ownership:
  - DNS-SD: dnssd.library through `McpFind`;
  - TCP and TLS: bsdsocket and `mcptls.library` through `Call*`;
  - the engine's own remote client, OAuth and configuration: the engine;
  - WebSocket: the port's `oc_ws` until aros-websockets offers a service (independent front).
- mcp.library learns nothing of OpenCode. Library changes are generic and their ABI is
  provisional.
- **Two paths per server, chosen by reachability and trust, never both by default:**
  - (a) direct: the engine dials;
  - (b) bridged: an attachment through mcp.library.
- **Discovery is never trust.** Nothing is contacted by being discovered, and no credential
  comes from TXT.
- **Runtime additions are owned by the front end and re-applied.** The engine's configuration
  files are never written.
- Only tools are proxied. Phase 1's call semantics hold: bounded slots, no replay, distinct
  effects, cancellation into mcp.library.
- No credential in URLs or logs. Bounded tables, no unbounded allocation.

## Steps

### O6: discovery in the front end (read-only)

**Closed 2026-12-07** ([note](../research/2026-12-07-opencode-o6.md)), after the maintainer's
review and a cycle check on m68k: eight start and stop cycles with the same announcements. From
cycle 2 the free memory after a cycle was identical to the byte, so retention is stable and nothing
grows.
Built generic, not in the bridge:

- `src/core/mcp_disc`: the directory, keyed by endpoint;
- `src/app/mcp_watch`: the AROS process polling `McpFindRun`;
- `mcpdiscover WATCH`.

mcp.library: `McpFind` followed at most 16 instances per run whatever `MCPD_Max` said. It now
follows as many as it keeps, with no ABI change.

Results: host 29 checks; hosted AROS 19/19; m68k 17/17 with memory figures.

The plan as approved, for reference:

- **Deliverable:** `client/oca_disc` runs `McpFindRun` periodically with a bound, in the front
  end's own process, never in the window's task. It keeps a fixed table (16 to 32 entries) and
  emits added, changed and removed events.
- **Identity:** a normalized endpoint (address, port, path, and the TLS expectation), plus the
  instance name for display.
- **Contract question (decision needed):** how a client tells TLS from plaintext. The options:
  - (i) follow the draft: discovered means https; a `PLAIN` endpoint is lab-only and needs
    explicit configuration;
  - (ii) add a TXT key for plaintext lab endpoints and a field to `McpFound` (a provisional ABI
    change).
  - Recommendation: (i). Never fall back from TLS to plaintext.
- **Tests:**
  - hosted AROS: instances published by `mcpserver PUBLISH` (on AROS) and by the host's Avahi
    (`AROS_HOST_TAP`), added and removed while browsing; the table's bound; cancel on quit;
  - m68k: the same browse, staged (no TLS needed).

### O7: one list (read-only)

- **Sources:**
  - the engine's `GET /api/mcp?location[directory]=` (status per name), through libcurl with
    pairing's Basic;
  - O6's table;
  - the bridge's own attachments (which `GET /api/mcp` does not show).
- **Merge** by normalized endpoint, each entry keeping every origin (engine, discovered,
  attachment). Name collisions are shown, never resolved silently.
- **UI (decision needed):**
  - recommended: extend the port's existing "MCP servers" list in its Status window, in
    `patches/` (the port's code is not changed upstream);
  - `mcpattach` gets the same list in its log for benches (headless).
- **Tests:** hosted, with the engine holding a remote server configured, a discovered AROS
  endpoint and a host endpoint. The merged list read from the log, plus a screenshot; the
  window's gap measured while the engine is slow.

### O8: connect and manage

- **(a) direct:** `PUT /api/experimental/mcp/{name}` with `protocol: auto`; `connect`,
  `disconnect`, `DELETE`.
  - A protected endpoint gets `headers: {Authorization: Bearer ...}`. The token comes from a file
    the user names, never from TXT, and is never shown.
  - TLS needs the engine's host to trust the authority. AROS cannot provide it, which is a reason
    for (b).
- **The front end's list** is persisted on AROS without secrets (token file paths only, a file
  in `ENVARC:`). It is re-applied after the engine restarts, which the front end detects with
  `GET /api/mcp`.
- **(b) bridged:** an attachment per server (O9).
- **Choice rule, shown to the user:**
  - (a) when the engine's host can reach the server and verify it;
  - otherwise (b): only AROS reaches it, an mDNS name only AROS resolves, or AROS's trust.
- **Tests:**
  - (a) against a host server and an AROS `mcpserver` with a token, as in `ocauth`;
  - re-application after an engine restart;
  - a wrong token: `needs_auth`, shown, not retried.

### O9: the engine using remote tools through mcp.library (bridged, N servers)

- **Deliverable:** `oca_bridge` generalized to N attachments (bounded, about 4 to 8) in one
  process:
  - each with its own name, link, catalog selection, generation and slot limit;
  - one shared worker pool;
  - pairing's session token shared by all;
  - per server: era auto, `MCPC_TlsCA` and name, and `MCPC_AuthToken`.
- **A refused server** (401 from it, or TLS) stops that attachment only.
- **Memory:** measured per attachment, and the answer buffers sized per attachment. Phase 1's
  1.2 MB per bridge is mostly per-slot buffers; the target is a measured figure, not a promise.
- **Limits stated:**
  - tools only;
  - the catalog frozen per connection, no `list_changed`;
  - an upstream legacy server's cancel semantics vary, so the effect is "unknown" and reported.
- **Tests:** host (ASan, TSAN) with N `posix_server`s, legacy and modern, some with TLS and a
  token; then hosted AROS with remote servers on the host.

### O10: validation in both directions

The benches grow at each step. O10 is the full matrix:

- legacy and modern servers upstream;
- TLS verified, and refused on a name mismatch;
- tokens right, wrong and absent;
- discovery add and remove while attached;
- cancellation from either side;
- recovery:
  - after the engine restarts (re-application);
  - after a server restarts;
  - on a lost connection, with no replay;
- the window's responsiveness throughout;
- no credential in any output.
- **m68k:** O6 and a memory figure, staged with the probes first.

## Order

1. O6, then O7 (read-only; settles identity).
2. O8(a), mostly proven by O4 and `ocauth`.
3. O8(b) and O9 together.
4. O10's matrix closes the phase.

Each step ends with its benches and a report before the next.

## Decisions requested from the maintainer

1. TLS versus plaintext in discovery: (i) the draft as is (recommended), or (ii) a TXT key and a
   field in `McpFound`.
2. UI: extend the port's Status list through `patches/` (recommended), or `mcpattach`'s window
   only.
3. Persisting the front end's server list in `ENVARC:` without secrets.
4. Bounds: 16 to 32 discovered entries, 4 to 8 bridged attachments.
5. m68k scope: discovery and memory only, until the entropy front delivers.
6. `McpFind` change notification: polling now, no ABI change (recommended).

## Risks

- The engine's routes are experimental (pinned to v2.4.5); every bench checks the version.
- Memory on m68k.
- mDNS names the engine's host cannot resolve.
- Name collisions across sources.
- The engine leg is plaintext without a TLS front.

None of these blocks the hosted work.

# Notes from phase 1 (2026-12-06)

- `examples/opencode4aros/client/` holds the scope; nothing is built.
- Client-MCP attachments do not appear in the engine's `GET /api/mcp`, so not in the app's "MCP
  servers" list (O7 must show them from the bridge).
- The bridge's layers (`oca_core`, `oca_bridge`, a caller, `oca_link`, `oca_front`) are the base
  for O9.
- 2026-12-06: O5.1 closed (approved). Phase 2 approved with the decisions above.
- 2026-12-07: O6 done and reported, then closed after the m68k cycle check (stable). O7 started.
- Principle (maintainer, 2026-12-07): a failure of the test infrastructure does not void evidence
  already obtained; only the tests whose validity it compromised are repeated.
- 2026-12-07, maintainer's direction for O7:
  - three attributes kept apart in the list: Source (Engine, DNS-SD, Bridge), Access (Direct or
    Bridge, when known) and State (Available, Connected, Disconnected, Error);
  - images or markers beside text;
  - several sources merged only when the endpoint's identity is confirmed; never on a name alone;
  - the engine's missing URLs documented, and the engine not changed;
  - O7 limited to discovery and display.
- 2026-12-07: **O7 done**, awaiting review ([note](../research/2026-12-07-opencode-o7.md)):
  - `mcp_srvlist`, generic (host, 38 checks);
  - patch 0002: Source, Name, State, Access and URL columns with distinct images;
  - hosted 11/0, plus the NODISCOVER boot; screenshot in `examples/opencode4aros/img/`.
  - The engine gives no server URLs, so engine rows stand apart and a coinciding name is marked.
  - Found on the way and recorded separately: a second launch of the app in one boot is
    unreliable, already without O7 ([ISSUE-0026](ISSUE-0026.md)).
- 2026-12-07: **O7 approved** and published. ISSUE-0026 is to be evaluated before phase 2 is
  concluded. The Bluetooth Preferences' images are to be evaluated in O8. Why the ARDA endpoint
  is not listed: it is plaintext only, unannounced without `PLAIN`, and was not run in the
  benches; it belongs in O8(a) as a manual `http://` lab server (see the O7 note). O8(a)
  started.
- 2026-12-07: **O8(a) done**, awaiting review ([note](../research/2026-12-07-opencode-o8a.md)):
  - `mcp_srvcfg`, generic: the managed servers persisted without secrets (host, 36 checks);
  - patch 0003: add and remove on the engine (direct), re-applied once per connection after
    a restart, a server in error not retried; managed engine rows merge with their DNS-SD
    announcement by URL;
  - hosted 14/0 with an engine restart.
- 2026-12-07: O8(a) approved, published. ARDA demonstration (3/0): `arda` as a manual `http://`
  lab entry, connected; `arda_sysinfo` called by the engine with ARDA's answer. `ardamcp` gained
  `HOST`; an unattended `PROMPT` waits for the managed servers (patch 0003). ardamcp's TLS,
  authentication and publication: [ISSUE-0027](ISSUE-0027.md). Next: O8(b) with O9.
- 2026-12-07: **O8(b) with O9 built and benched**; closed only after the corrective step on Ash's independent validation ([note](../research/2026-12-07-opencode-o8b-o9.md)):
  - `mcp_hub`, generic and reusable by aros-agents: up to 8 remote servers at once (default 4),
    one bounded worker pool, a token, CA and era per server, a refused server stopped alone, an
    unreachable one backing off alone, all memory fixed (13512 bytes); host 65 checks, ASan and
    TSAN;
  - `oca_multi`: one attachment per server (130472 bytes each) over one hub; host 24 under ASan
    and 24 under TSAN with the engine v2.4.5 (`make check-multi`);
  - `mcp_srvcfg`: an access field, direct or bridge (`mcp-servers 2` only when bridged), 45
    checks; `mcp_srvlist`: one origin's two names for one URL are two rows (a hidden Error found
    by the bench), 40 checks;
  - patch 0004: bridged servers through `oca_mfront`, Access Direct/Bridge, the Token file's
    `MUII_PopFile` button (native ASL requester, the path filled, editable, content never shown);
  - hosted 18/0, with every server on AROS's loopback (only the bridge reaches them): TLS with
    `BRIDGECA` and a token, a wrong token refused alone, a late server, three calls in one turn,
    a removal, an engine restart with the attachments back by themselves, no secret written;
  - one "Insufficient randomness" on an engine link, which recovered by itself:
    [ISSUE-0028](ISSUE-0028.md). Bluetooth Preferences' LEDs evaluated, not adopted.
- 2026-12-07: **Corrective step on Ash's independent validation of `410340a` done**
  ([ISSUE-0029](ISSUE-0029.md); Ash's report: [note](../research/2026-12-07-ash-validation-410340a.md)):
  - a refused native token stops at once with its reason;
  - a certificate that fails verification stops, not retried;
  - `mcpattach` exits 10 on a terminal stop;
  - Bearer copies are wiped;
  - OpenCode4Aros 1.0.0 with `oc_aros_crash.c`, patches 0001 to 0004 rebased, and 0005 for the
    catalog.

  Results: host `fault_check` 10/0, `check-multi` 24/24; hosted `ocfault` 12/0 and the 1.0.0 app
  in German 18/0. **O8(b) with O9 is done.** Next: O10.
- 2026-12-07: **O10 run and closed; phase 2 done** (the maintainer's decision, option (a)):
  - [plan](../research/2026-12-07-o10-plan.md), [results](../research/2026-12-07-o10-results.md);
  - one hosted run, 17 passed and 1 failed of 18, kept as recorded;
  - G1 mixed eras, G2 a TLS name mismatch and G3 passed. G3 has two different events: a cancel by
    the engine, carried to the server, and an interruption caused by the server going away,
    carried to the engine;
  - G4 was accepted on its functional evidence: recovery, isolation, and no replay by the
    servers' counters. The detach and reattach path is covered by `multi_check`, approved
    before. The failed check expected a detach that the scenario did not need.

## Limits that remain (phase 2 as closed)

- **What is proxied:** tools only. The catalog is frozen per connection (no `list_changed`), and
  an attachment carries at most 8 tools.
- **URLs:** an IPv4 address in a bridged URL.
- **The app:** one launch per boot ([ISSUE-0026](ISSUE-0026.md)).
- **The hub:** it notices a dead server only on its next use, and its TLS refusal note does not
  name the cause (the phase 1 bridge does, since ISSUE-0029).
- **The engine:** its routes are experimental and pinned to v2.4.5.
- **m68k:** discovery and memory only. The bridge cannot run there without entropy.
- **Translations:** the German and Dutch entries await a native speaker's review. The port's
  catalog names (`deutsch`, `nederlands`) differ from AROS's (`german`, `dutch`), a question for
  Ash.
- **The port's `oc_net.c`:** its two body copies are freed without a wipe; they belong to the
  port.
- **Ash's validation:** what Ash did not test remains unvalidated by Ash.

Follow-ups stay in their own issues: [ISSUE-0026](ISSUE-0026.md), [ISSUE-0027](ISSUE-0027.md),
[ISSUE-0028](ISSUE-0028.md), [ISSUE-0020](ISSUE-0020.md), [ISSUE-0022](ISSUE-0022.md).
