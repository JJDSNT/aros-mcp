---
id: ISSUE-0027
title: "ardamcp: TLS, authentication and automatic DNS-SD publication through mcp.library"
status: review
priority: medium
type: feature
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0018, ISSUE-0013]
---

# Why

`ardamcp` (`src/arda/ardamcp.c`, ISSUE-0018) exposes ARDA's diagnostics as MCP tools, but only over
plaintext HTTP and without authentication.

- **No discovery.** Under the phase 2 decision (ISSUE-0024: a discovered endpoint is https), it
  is not announced unless `PLAIN` is given, and announced so it would be listed with a wrong
  scheme.
- **Only by hand, in a lab.** It can be used only as a manual `http://` lab entry, as in the
  O8(a) demonstration ([O8(a) note](../research/2026-12-07-opencode-o8a.md)).
- **The known risk.** ISSUE-0018's agent run named it first: the endpoint is announced and open
  without authentication, and AROS does not isolate programs.

The maintainer asked for this evolution on 2026-12-07. Manual HTTP stays restricted to the lab.

# What

Bring `ardamcp` to what `mcpserver` already does, reusing mcp.library's infrastructure and adding
nothing ARDA-specific to the library.

- **TLS:** `TLSCERT`/`TLSKEY` options passing `MCPA_TlsCert`/`MCPA_TlsKey`. `mcptls.library` is
  opened only for such an endpoint (ISSUE-0013 T3). It is hosted only while m68k has no entropy
  source (ISSUE-0020).
- **Authentication:** `TOKENFILE`, with `MCPA_AuthToken` read from a file, never from the command
  line or the environment. It is refused over plaintext unless `PLAINAUTH` marks a lab, as in
  `mcpserver` (ADR 015).
- **Automatic publication:** with TLS, `PUBLISH name` announces the endpoint by DNS-SD with no
  `PLAIN` (`_agents._tcp`, subtype `_mcp`, the draft's TXT). It is then discovered as https and
  can be added from discovery (O8(a)), with its token file named by the user.
  - `HOST` as in `mcpserver`, for the announced address.
  - A plaintext endpoint stays unannounced without `PLAIN`, and manual `http://` stays a lab
    entry.
- **Defaults:**
  - loopback only unless `LISTEN` is given;
  - tools only as named by `EXPOSE`;
  - control tools still behind their own confirmations (ISSUE-0018);
  - `ALLOW` path prefixes unchanged.
- **Shared code:** the option parsing and endpoint tags shared with `mcpserver` should move to a
  small common module rather than be copied. Whether that module is `src/app` or generic is to be
  decided when it is written.

# Tests

- **Host:** none of this logic is new in the library; any shared option module gets host tests.
- **Hosted AROS:**
  - TLS with a token: discovered by `mcpdiscover`/`McpFind`;
  - added from discovery in the app (O8(a)) with its token file, and a read-only tool called by
    the engine;
  - a wrong token: refused (401), shown as Error, not retried;
  - plaintext with a token and without `PLAINAUTH`: refused at start;
  - plaintext with `PUBLISH` and without `PLAIN`: not announced.
- **m68k:** plaintext only and unannounced until entropy exists. Memory measured with TLS absent.

# Open questions

- Whether ARDA's own agent port (7777, loopback) needs authentication when `ardamcp` and the agent
  run on one machine without isolation. It is outside `ardamcp`, and belongs to aros-matter.
- The certificate's provisioning on AROS (who makes it, where it lives). The benches use
  `tests/opencode/aros51_certs.py`.
- 2026-12-07: **implemented with ISSUE-0010, awaiting the maintainer's approval**
  ([note](../research/2026-12-07-i0010-i0027.md)).
  - **What `ardamcp` gained:** `TLSCERT`/`TLSKEY`, `TOKENFILE`, `PLAINAUTH`, `LABPLAIN`, and
    `PUBLISH` as https with TLS, through the module it shares with `mcpserver` (`src/app/mcp_secopt`).
  - **Unchanged:** exposure by name, `ALLOW`, ARDA's own controls, and ARDA on loopback.
  - **Hosted (`oc0027.script`): 16 passed, 1 failed** (a check's pattern: `mcpdiscover` prints the
    host name, `arosbox.local:8443`; corrected, not run again).
    - It was discovered as https and added from discovery with its token file.
    - The engine called `arda_sysinfo` over verified TLS with the Bearer token.
    - A wrong token was refused: `needs_auth`, applied once.
    - A token over plaintext without `PLAINAUTH` was refused at start.
    - Plaintext `PUBLISH` without `PLAIN` was not announced.
    - No secret was written.
  - **m68k:** plaintext only, unannounced (no entropy, ISSUE-0020). Built, not run.
  - **The open questions stay:** ARDA's agent port; certificate provisioning.
