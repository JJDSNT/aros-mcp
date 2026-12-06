---
id: ISSUE-0014
title: "DNS-SD gaps"
status: ready
priority: medium
type: feature
owner: jaime
milestone: M3
created_at: 2026-11-30
updated_at: 2026-12-05
blockers: []
depends_on: []
---

# Why

Parts of the M3 gate have no evidence.

# What

Interface or address change while published, IPv6 (the responder advertises AAAA but the server listens on IPv4 only), several interfaces, TTL expiry without goodbye.

# Publication and discovery through mcp.library (after L6 of ISSUE-0012)

Recorded at the maintainer's request, 2026-12-05. **Starts after L6**; it is not part of L2 to L6.

Today publication lives in `src/app/mcp_publish.c`, linked into `mcpserver`: a global
`DNSSDBase`, messages printed, the endpoint's plat tick borrowed. The library build refuses
`PUBLISH`. The step is to make publication and discovery a **generic** function of
mcp.library, for any endpoint and any provider:

- **Publication, an endpoint option.** Asked at creation by tag (instance name; off unless
  given), carried out by the endpoint's own process with dnssd.library opened there; its state
  in the endpoint's block, no global, nothing printed. Registered once the loop listens,
  withdrawn on stop and before dispose; retried as now when dnssd.library or mdnsd is absent.
  DNS-SD stays dnssd.library's and mdnsd's (AGENTS.md: do not duplicate DNS-SD).
- **What is advertised**: the draft's TXT keys only (`txtvers`, `proto`, `path`, `proto-ver`),
  nothing about the providers behind the endpoint or the system.
- **Discovery, a client function**: browse and resolve as `mcpdiscover` does, through the
  library, bounded and cancellable as a call (L4), for programs and agents on AROS.
- **Independent of any provider**: nothing in it knows ARDA or any other provider. The ARDA
  provider (ISSUE-0018, P1b) is its **first concrete use**, not its reason.
- **Conditions carried over**: ISSUE-0013 (never plaintext advertised by default; beyond the
  bench only with TLS) and the gaps below (no stale record: address change, IPv6, several
  interfaces, expiry), which this generic function must settle once for every endpoint.

Evidence asked for: an endpoint of the library published and found from AROS and from a host
browser, withdrawn on stop, absent dnssd tolerated, memory balance through publish and
withdraw; hosted, then m68k.

**Acceptance test** (maintainer, 2026-12-05): from the Linux host, with **no prior knowledge of
the emulated AROS's address, host name or port**, discover the MCP endpoint it announces and use it:

1. Browse `_agents._tcp` (subtype `_mcp`) on the tap's link with a tool of the host that knows
   nothing of AROS (Avahi's `avahi-browse`, or an independent mDNS peer like `mdns_peer.py`, given
   no address); take the instance's SRV (target and port), its A/AAAA and TXT.
2. Build the URL from what was found only, as the draft says (`path` from TXT), and resolve the
   target's name to an address through mDNS.
3. Connect to it and complete an MCP transaction (`server/discover`, `tools/list`, one
   `tools/call`), validated against the official schema.
4. On the emulated m68k (Amiberry, TAP backend, `docs/test-benches.md`); hosted as well.
5. The test harness passes the host side nothing about AROS but the interface to listen on: no
   `192.168.166.2`, no port, no host name. The gate of the benches is not used for it (it needs
   the address); the test fails on silence by itself.

Optional, **not a blocker** (maintainer, 2026-12-05): **can an agent itself make use of the
discovery?** With the emulated AROS as the server, Claude Code is given no URL, address, name or
port, only an instruction in natural language, of the kind: "find the MCP endpoints announced on
the local network, set up a connection to one and use one of its tools". It may use the Linux
host's own commands (`avahi-browse`, `avahi-resolve`, `curl` and the like). Recorded: which commands
it chose, whether it found the endpoint, how it configured the connection (as a remote MCP server or
by speaking HTTP itself), which tool it called and with what result, and where it failed if it did.
The URL found by the acceptance test above is not given to it. If Claude Code is not available on
the bench, the scenario stays as a validation for later and does not keep this issue open.

TLS (ISSUE-0013) is not required for this test: it is a bench on an isolated tap; the plaintext
URL found is recorded as such.

# Validation steps

- [ ] address change
- [ ] IPv6 listener or no AAAA path
- [ ] two interfaces
- [ ] expiry
- [ ] (after L6) publication as an endpoint option of mcp.library, withdrawn on stop
- [ ] (after L6) discovery through the library
- [ ] (after L6) acceptance: the host finds the emulated AROS's endpoint knowing nothing of it, and
  uses it (MCP transaction)
- [ ] (optional, not a blocker) an agent (Claude Code) given only a natural-language instruction
  discovers, connects and calls a tool on the emulated AROS

# Success / failure criterion

- Success: each case tested hosted.
- Failure: a stale or unreachable endpoint stays advertised.

# Log

- 2026-11-30: created.
- 2026-12-05: ISSUE-0018 (ARDA provider, after L6 of ISSUE-0012) uses publication and discovery of a diagnostic endpoint as an integration scenario that depends on this issue.
- 2026-12-05: generic publication and discovery through mcp.library recorded as a step after L6 of ISSUE-0012; ISSUE-0018 is its first concrete use.
- 2026-12-05: acceptance test set by the maintainer: discovery from the Linux host with no prior knowledge of address, name or port, URL resolution and an MCP transaction, on emulated m68k; Claude Code optional, not a blocker.
- 2026-12-05: the Claude Code scenario is about the agent using discovery itself: no URL given, only a natural-language instruction; Linux commands allowed; emulated AROS as server; for later if unavailable, never a blocker.
- 2026-12-05: publication (endpoint option) and discovery (`Find*`) through mcp.library, one source
  with the linked programs; **acceptance passed on emulated m68k** (the host found, resolved and used
  the endpoint knowing nothing of it); the library works without dnssd.library. Claude Code found the
  endpoint by itself but could not use it: the endpoint refuses its own address as `Host`, and the
  bench's allow list missed the RTK forms. Evaluated against #2447 (closed): defects of the version-1
  find to fix (case, cancel on removal, bounded resolves, addresses, recovery after LOST); move onto
  `DNSSD_FindA()` only if it is accepted upstream. [Evidence](../research/2026-12-05-dnssd-library.md).
