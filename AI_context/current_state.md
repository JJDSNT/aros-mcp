# Current state — aros-mcp

Updated: 2026-12-17

Research backlog, 2026-12-17: [ISSUE-0034](issues/ISSUE-0034.md) records optional
MCP Skills distribution (SEP-2640, Beta specification); [ISSUE-0035](issues/ISSUE-0035.md)
records Code Mode integration patterns and the existing OpenCode pilot evidence.
Neither is active implementation or an Express requirement; retained priorities,
transport and ABI gates are unchanged. See [roadmap](../docs/roadmap.md#optional-skills-distribution-and-code-mode-research-backlog).

Test benches, 2026-12-15: `run_hosted.py` and `run_amiga.py` compose the guest as an overlay of
the image (`tests/aros/guest_overlay.py`) instead of copying it per run (`~/aros-sdk` POLICY section 6).
Hosted was verified on the `2026-12-12-37ec9a91d0-image` pair: `clock.script` (server closes after
the 10 s read limit, host rc 0) and `start.script` (10 points, 0 failures). The image was unchanged
(mtime, ctime, size of every entry) and no mount was left behind. m68k has not been run since the
change (no qualified m68k pair or image is registered). `AROS_HOST_TAP=1` still copies, as an
explicit fallback.

## Now (2026-12-08)

Stage D expansion is paused at `b8e30b7`, with its scope and evidence
retained. The maintainer accepted aros-agents D4 within the hosted x86_64
loopback scope (`4e9bdb9`, acceptance record `296a99d`). D4 required no
functional MCP changes. aros-inference E5 is the priority. OpenCode follow-up,
transport expansion and public ABI stabilization remain deferred.
ISSUE-0016 remains an independent investigation unless it identifies a
concrete ABI impact. [Consumer evidence](../docs/consumer-integration-review.md)

### Accepted stages and retained transport work

The maintainer accepted stages A and B at `108b600` on 2026-12-08 within
their demonstrated scope. The [stage B evidence](research/2026-12-08-http-async-a-b.md)
retains the outstanding SMP, async TLS, whole-path stack and independent SDK
qualification, plus the identical m68k AvailMem baseline failure. The experimental
artifact is available for the separate aros-agents D4 review. The maintainer also
accepted the ISSUE-0032 and ISSUE-0033 corrections, with independent checks still
recorded in those issues.

The maintainer accepted [stage C](research/2026-12-08-managed-client-c.md) at
`931204e` within its implemented and qualified scope. The optional managed client reuses the hub engine and the native HTTP
runner. Hosted and m68k passed the native fixtures and the original B binary
compatibility run. Stage D is authorized for Streamable HTTP SSE, native stdio and Exec in both
roles, a bidirectional stdio/Exec adapter, and native WS/WSS in both roles.
The first [stage D increment](research/2026-12-08-stage-d-sse-resume.md)
covers bounded legacy SSE client resumption and passes the official
`sse-retry` scenario. The [stdio framing and message tests](research/2026-12-08-stage-d-stdio.md)
exercise direct host and native DOS pipes. The same fixtures now exercise
shared HTTP/stdio dispatch and [DOS packet ownership](research/2026-12-08-stage-d-stdio.md#dos-packet-lifecycle-and-shared-dispatch)
through orderly closure. Library-managed stdio execution and MCP cancellation
are still in D. The [original transport plan](../docs/client-execution-and-transports.md#stage-d-bindings-and-qualification)
retains its scope and acceptance criteria.
[Joint plan](../docs/client-execution-and-transports.md)

## Previous state (2026-12-07)

**Phase 2 of the OpenCode pilot is done** (ISSUE-0024, O6 to O10). No new front of development is
open; the next one waits for the maintainer.

The remaining backlog. These issues stay open with their limitations; none is in progress:

- **OpenCode pilot:**
  - [ISSUE-0026](issues/ISSUE-0026.md): a second app launch in one boot;
  - [ISSUE-0028](issues/ISSUE-0028.md): the "Insufficient randomness" seen once, for aros-matter's
    entropy work;
  - phase 2's limits, listed in [ISSUE-0024](issues/ISSUE-0024.md).
- **Reviews and questions:**
  - the German and Dutch catalog entries (patch 0005) and the pt-BR one (0006);
  - questions for Ash: the catalog names, and the port's `oc_net.c` copies.
- **Library and protocol:**
  - [ISSUE-0020](issues/ISSUE-0020.md): TLS follow-ups;
  - [ISSUE-0022](issues/ISSUE-0022.md): dual-era follow-ups;
  - [ISSUE-0019](issues/ISSUE-0019.md): more transports;
  - [ISSUE-0011](issues/ISSUE-0011.md): client multi round-trip requests;
  - [ISSUE-0005](issues/ISSUE-0005.md): subscriptions;
  - [ISSUE-0008](issues/ISSUE-0008.md): m68k run-time cost;
  - [ISSUE-0007](issues/ISSUE-0007.md): comparison with cMCP;
  - [ISSUE-0016](issues/ISSUE-0016.md): application.library;
  - [ISSUE-0031](issues/ISSUE-0031.md): OAuth, an evaluation only, with no commitment;
  - [ISSUE-0020](issues/ISSUE-0020.md) also holds, since ISSUE-0027, `ardamcp` on m68k and
    certificate provisioning;
  - [ISSUE-0030](issues/ISSUE-0030.md) also holds, since ISSUE-0010, whether the library should
    enforce the plaintext policy;
  - [ISSUE-0030](issues/ISSUE-0030.md): the public ABI of mcp.library (modularization,
    asynchronous calls, the L6 points), with no decision taken in advance.
- **Closed 2026-12-07 after the maintainer's review**, their limitations kept in each issue:
  ISSUE-0001, 0002, 0003, 0009 (superseded) and 0012 (the internal library). Then ISSUE-0010
  (plaintext off loopback needs TLS or `LABPLAIN`) and ISSUE-0027 (`ardamcp` with TLS, Bearer and
  https publication, through `src/app/mcp_secopt` shared with `mcpserver`). Hosted 16 passed, 1
  failed: the checker's pattern, not the product ([note](research/2026-12-07-i0010-i0027.md)).
  Then ISSUE-0004, the official conformance tool. **No full conformance is claimed**
  ([note](research/2026-12-07-i0004-conformance.md), raw results archived):
  - both revisions' requirement sets were run, the server and the client, and every failure
    classed and linked to its front (0005, 0011, 0022, 0031);
  - the Inspector 2.18.0 was run;
  - one client defect was fixed, the era probe: run on the host, built for AROS, not yet run on
    AROS.

## Before (2026-12-06)

**ISSUE-0018 (ARDA) is done** ([evidence](research/2026-12-05-arda.md)): the ARDA client, the read-only
diagnostics, memory reading and control behind exposure by name, publication by DNS-SD, and Claude
Code finding the endpoint by itself and diagnosing the emulated m68k AROS. **ISSUE-0013 (TLS) is
done on hosted AROS** (T5, [closing evidence and limitations](research/2026-12-06-tls-t5.md);
not on m68k, which has no entropy source; deferred work in ISSUE-0020, after the dual-era work). T1: TLS as an optional transport of the loop over a private mbedTLS, the linked
`mcpserver` first ([T1](research/2026-12-06-tls.md), [ADR 012](../docs/adr-012.md), proposed);
plaintext endpoints are announced only with `PLAIN`. T2: several TLS endpoints at once
([T2](research/2026-12-06-tls-t2.md)): per-instance arenas charged by task, mbedTLS's own mutexes
(SignalSemaphores on AROS), no lock spanning a handshake, plain endpoints untouched, the transport
independent of plat (no circular dependency for a `mcptls.library`); host ASan and TSAN clean.
Its m68k cost (a semaphore per allocation, +19 %) was measured and removed (+0.7 %). Follow-ups
kept open: handshake latency on m68k (about 20 s) and a handshake blocking the other connections
of its endpoint. T3: TLS through mcp.library ([T3](research/2026-12-06-tls-t3.md)): a CRT-free
`mcptls.library` opened only for an endpoint with `MCPA_TlsCert`; hosted, two TLS endpoints at once
through it pass OpenSSL's checks; m68k refuses for want of entropy. T4: client TLS
([T4](research/2026-12-06-tls-t4.md)): calls through mcp.library with `MCPC_TlsCA` verify the
server's certificate and name (no unverified mode), the call's deadline and cancel cover the
handshake, nothing is sent on a refusal; host (ASan, TSAN) and hosted AROS pass, mcptls.library
expunges after use. T5: a TLS endpoint discovered and called as written on AROS, both sides
through the library; the whole TLS matrix green from one build. **ISSUE-0021 (dual-era MCP,
2025-11-25 and 2026-07-28)**: D0 evaluation done ([D0](research/2026-12-06-dual-era-d0.md)): one
dispatcher with the era per request, a stateless legacy server, no cMCP source taken; D1 to D3
approved. D1 (server) done: the legacy era in the shared dispatcher, stateless, modern answers
byte-identical, the Python and TypeScript SDK clients served. D2 (client) done
([D2](research/2026-12-06-dual-era-d2.md)): one run routine for the library and `mcpcall`, auto
probes once, legacy initializes, nothing asked for is sent twice (`MCPR_STALE`). D3 done
([D3](research/2026-12-06-dual-era-d3.md)): hosted AROS in both roles with and without TLS, and
**Claude Code's own MCP client calling the AROS endpoint natively** (modern era); m68k plaintext in
both eras. ISSUE-0021 closed; ADR 013 proposed; deferred limitations in ISSUE-0022. Next, per the
maintainer's recorded direction: the OpenCode pilot ([opencode-interoperability.md](../docs/opencode-interoperability.md)). Pilot step 1 done statically ([contract](research/2026-12-06-opencode-client-mcp-contract.md)): outbound WebSocket, engine as legacy MCP client (2025-11-25, no probe), Basic/`auth_token` or a 60 s single-use ticket, location on the engine's host, attachments absent from `GET /api/mcp`. Step 2 diagnostic done ([note](research/2026-12-06-opencode-attach-step2.md)): the v2.4.5 engine binary, a host responder and a local fake model, 33 checks, 0 failures (`make test-opencode`); tools reach the model through Code Mode, interrupt sends `notifications/cancelled`, a call lost with its connection is reported as an unknown tool, no replay. Phase 1 of the widened OpenCode workstream (O1 to O5, ISSUE-0023) is done on hosted AROS. Its
public reference implementation is [examples/opencode4aros](../examples/opencode4aros/README.md)
([O5 note](research/2026-12-06-opencode-o5-reference.md); [O3 to O5](research/2026-12-06-opencode-o3-o5.md),
superseded in part):

- **O3.** One portable bridge (plat and its bounded worker pool; only the caller differs:
  mcp.library on AROS, `mcp_run_call` on the host) carries engine calls to a native tool. Its
  WebSocket is the port's own `oc_ws` over contrib's libcurl and OpenSSL, built by `deps.sh`. The
  earlier `oca_ws` was withdrawn: its `arc4random_buf` masks could fall back silently to a weak
  source. curl's randomness comes from OpenSSL and `getentropy()`, which fails loudly.
  - Front ends: `mcpattach` with its own Zune window, and **the OpenCode4Aros app itself** with
    `patches/` (an "AROS tools" section in its Status window).
  - Behaviour: cancellation reaches the library, effects stay distinct, a lost call is never
    replayed, and BUSY gives a structured refused event (id, reason, effect none, generation,
    slots occupied) with the native server confirming that the refused call never reached it.
  - Results: 13 checks on AROS (`mcpattach`, longest window gap 115 ms), 6 with the patched app,
    24 on the host under ASan/UBSan and under TSAN.
  - `mcpserver` registers `test_*` tools only with `TEST`.
- **O4.** The engine is a direct client of the AROS endpoint: 37 checks over legacy, auto and
  2026-07-28.
  - **Fixed:** a query in the request target gave 404 (`mcp_http.c`), which made `auto` fall
    back to legacy.
  - **Era observability, [ADR 014](../docs/adr-014.md) proposed**
    ([evidence](research/2026-12-06-era-observability.md)). The server counts answered requests
    by era and version refusals; the client keeps why it chose its era, its fallbacks and resets.
    No allocation or lock is added. With it, `auto` on a dual endpoint is 6 modern and 0 legacy,
    and the independent `NOLEGACY` check agrees. `make test-era` gives 166 PASS (ASan, TSAN);
    m68k compiled.
  - **Recorded:** legacy `notifications/cancelled` is not acted on, now with evidence in
    ISSUE-0022.
- **O5.** Done: README, Makefile, server, patches, client scope, pinned deps (a clean `deps.sh`
  run), screenshots, benches.
- **O5.1** ([ISSUE-0025](issues/ISSUE-0025.md), [note](research/2026-12-06-opencode-o51.md)),
  **closed 2026-12-06 with the maintainer's approval** (remaining limitations kept in the issue);
  Phase 2 approved 2026-12-06 (ISSUE-0024, decisions recorded there), in sequence. **O6 closed
  2026-12-07**, including the m68k start/stop cycle check (stable, no cumulative growth) ([note](research/2026-12-07-opencode-o6.md)):
  `mcp_disc` (host, 29 checks), `mcp_watch` and `mcpdiscover WATCH` (hosted 19/19, m68k 17/17
  with memory); `McpFind`'s fixed 16 instances per run fixed. **O7 approved 2026-12-07** ([note](research/2026-12-07-opencode-o7.md)): one "MCP servers" list with Source,
  State and Access kept apart (generic `mcp_srvlist`, host 38 checks; patch 0002; hosted 11/0 and
  the NODISCOVER boot). Engine rows have no URL (the engine gives none), so they never merge. A
  second app launch in one boot is unreliable, already without O7 ([ISSUE-0026](issues/ISSUE-0026.md),
  to be evaluated before phase 2 ends). **O8(a) done 2026-12-07, awaiting review**
  ([note](research/2026-12-07-opencode-o8a.md)): generic `mcp_srvcfg` (host 36 checks), patch 0003
  (add/remove on the engine, re-applied after an engine restart, no secret persisted; hosted 14/0).
  Approved and published. ARDA demonstration: `arda_sysinfo` called by the engine through a
  manual `http://` lab entry (3/0). `ardamcp`'s TLS, authentication and DNS-SD publication:
  [ISSUE-0027](issues/ISSUE-0027.md), done 2026-12-07. **O8(b) with O9 done 2026-12-07, after the corrective step on Ash's independent validation of `410340a`** ([ISSUE-0029](issues/ISSUE-0029.md), [Ash's report](research/2026-12-07-ash-validation-410340a.md): terminal failures stop with their reason and exit 10, Bearer copies wiped, OpenCode4Aros 1.0.0 with patch 0005 for the catalog; host 10/0, hosted 12/0 and the 1.0.0 app in German 18/0)
  ([note](research/2026-12-07-opencode-o8b-o9.md)): generic `mcp_hub` (several remote servers at
  once, each isolated, its own token and TLS, bounded; host 65 checks under ASan and TSAN),
  `oca_multi` (host 24/24 under ASan and TSAN), patch 0004 (bridged servers, Access, the Token
  file's ASL button; hosted 18/0). `mcp_srvlist` no longer hides one origin's second name for one
  URL. One "Insufficient randomness" on an engine link, recovered:
  [ISSUE-0028](issues/ISSUE-0028.md). **O10 closed and phase 2 done 2026-12-07** ([results](research/2026-12-07-o10-results.md): 17 of 18 kept as recorded, G4 accepted on its functional evidence with `multi_check`). No new front started. O5.1's
  results:
  - the patched app unattended (`SECS`, `PROMPT`, `AROSTOOLS`): 7 checks;
  - the native era independent of the engine's, read from endpoint counters; two clients in one
    location; cancel at both pre-send points made deterministic by bench-only gates; WSS on the
    engine leg and TLS on the native leg, wrong authorities refused. Host 27 checks (ASan,
    TSAN), hosted AROS 24 (12 bridges);
  - m68k: `mcpattach` builds (contrib OpenSSL/curl for m68k) and refuses at start for want of
    entropy, 3 checks; without the check libcurl's init never returned there;
  - observation: an mcp.library endpoint runs one plain tool at a time by default
    (`max_sync = workers - 1`);
  - **authentication, ADR 015, accepted and implemented (2026-12-06)** ([ADR 015](../docs/adr-015.md),
    [evidence](research/2026-12-06-opencode-auth.md)):
    - **endpoints:** a static Bearer token over TLS (`mcpserver TOKENFILE`, `MCPA_AuthToken`).
      It is checked after Host/Origin and before path and method, compared in constant time; a
      refusal is 401 with `WWW-Authenticate: Bearer`, counted, and reaches no tool. A token over
      plaintext is refused unless `PLAINAUTH`. Clients: `mcp_peer.bearer`, `MCPC_AuthToken`,
      `mcpcall MCP_TOKENFILE`; a 401 is `MCPR_AUTH`, with no era fallback;
    - **bridge:** pairing (`PAIR`, `TOKENFILE`), so the server password never reaches AROS. A 401
      from the engine or the native endpoint stops it ("pair again"), with no retry loop.
      `NATIVETOKEN` serves the native leg;
    - **the engine's session token, from its source:** HMAC of the password, 30 days, stateless.
      It survives a restart with the same password, is invalidated by a new one and expires; all
      three tested;
    - **ticket:** evaluated, not adopted (minting needs the same credential; a credential in a URL
      that the engine logs on refusal). No OAuth;
    - **tests:** unit (`t_auth`); `make test-auth`; the engine against our endpoint 10/10;
      `make test-auth-opencode` 27/27; hosted AROS `ocauth.script` 21/21 (mcpcall, the engine in
      direct mode, `mcpattach` paired, expired token, wrong native token). No credential found in
      the outputs of our programs. Not run: Claude Code and the SDKs against a protected
      endpoint, m68k (no TLS);
  - **two TLS stacks in the bridge**, curl/OpenSSL and `mcptls.library`:
    [evaluation](research/2026-12-06-bridge-crypto-duplication.md), alternatives only (curl over
    mbedTLS first to measure; a curl backend over mcptls or a shared WebSocket service after the
    shared-TLS R4/R5);
  - **m68k benches are staged** (`run_amiga.py` progress markers, boot apart, `--stall`,
    `tests/aros/stages`): 116 s instead of 1 200 s. Finding: `curl_global_init` never returns
    without entropy, with or without `RAND_bytes` first;
  - `test_clock` read only the first segment of an answer (intermittent "left after the queue:
    -1"): fixed in the test; `era_client_check.py` now reaps its servers at exit (an orphan stub
    was found);
  - **independent front:** how AROSTCP and other ports deal with m68k entropy is being
    investigated separately in aros-websockets (Codex). It is not merged here; ISSUE-0020 keeps
    the m68k entropy scope.

**Builds per SDK** ([note](research/2026-12-06-sdk-builds.md), from a downstream user's report):
`tools/build-aros.sh` takes `AROS_NODNSSD=1` (no `dnssd.h`: nothing announced, finds give
`MCPR_NODNSSD`) and `AROS_RTLIB` (instead of `-lgcc`). Every `$VER` is stamped with target, task
layout (`tc_SpinLock`) and library-base convention, read from the SDK
(`tools/aros-build-id.sh`). Checked on x86_64 and m68k, and hosted (`nodnssdbuild.script`, and
`find.script` as regression). Open: what "token auth" means to them (asked; direct-mode authentication is ADR 015); a run on a `tc_SpinLock` SDK; the r12 objdump heuristic was seen to give false positives with gcc and is not validated with clang.

Then (2026-12-06): phase 2 (O6 to O10, ISSUE-0024), since done. It covers discovery through
`McpFind`, one Zune list of engine-known and discovered servers, connect and manage, and the
engine using remote tools through mcp.library, validated in both directions. It does not wait for
aros-websockets or for TLS. The ARDA anomalies Claude
Code reported stay recorded as unverified leads ([ARDA](research/2026-12-05-arda.md)), outside
the MCP scope.

## Before (2026-12-05)

Resumed by the maintainer on 2026-12-05 for **ISSUE-0012, the internal mcp.library**. L1, the
shell, L2, an endpoint through the library, and L3, provider sessions through it (trial C, D, A
unchanged), are done and tested on hosted and m68k emulated:
[L1](research/2026-12-05-l1-library-shell.md), [L2](research/2026-12-05-l2-endpoint.md),
[L3](research/2026-12-05-l3-sessions.md), and L4, a client call through it
([L4](research/2026-12-05-l4-client.md)), and L5, expunge with everything and tasks that go
([L5](research/2026-12-05-l5-lifecycle.md)), are done. **L1 to L5 pass on the master build
`cf305037ad`, hosted and m68k.** The repetitions left at the suspension are done:
[repetitions](research/2026-12-05-repetitions.md). L6, sizes and latencies, done
([L6](research/2026-12-05-l6-cost.md)): ISSUE-0012 is in review. ISSUE-0014, DNS-SD publication and
discovery through the library, is done ([evidence](research/2026-12-05-dnssd-library.md)): the host
finds the emulated AROS knowing nothing of it, and Claude Code did so from a natural-language
instruction. Next: ARDA provider (ISSUE-0018).

m68k on the master image needs the bench without `pointer.prefs` (aros-matter B90, PR #2437 open):
with it, 2 of 9 runs crashed early; without it, none of 9.

The m68k bench had no network from the host to AROS (fixed; [test-benches.md](../docs/test-benches.md));
the m68k `lowmem` of 2026-11-30 is corrected and repeated. Host-side tests now need one valid MCP
transaction before they run. The master build (`cf305037ad`, `tools/build-master.sh`) is done; images
`~/aros-build-mcpmaster-hosted` and `~/aros-build-mcpmaster-m68k`.

Authorised on 2026-12-05: updating to the current master and repeating what is pending. The repetitions listed at
the suspension ([environments](research/2026-11-30-environments.md): m68k trial and times,
hosted on a current master, the 72 bytes, the call that never connected, CAMD drivers on m68k,
`GetUpTime()` on m68k) are not done; L1 ran on the newest images here, older than
upstream/master `cf305037ad`.

## Summary

M0 to M3 have working prototypes on hosted AROS x86_64: server, client and DNS-SD
publication and discovery. No gate is fully closed; what is missing is listed
below. No MCP conformance is claimed. m68k ran for the first time in the emulator: server, client and a
provider in another process.

## Gates

| Gate | Working | Still open |
|---|---|---|
| M0 | core, ownership, host tests; expunge (0012, done) | cMCP comparison (0007) |
| M1 | hosted server, 37 wire checks; official tool both revisions and Inspector (0004, done; no full conformance) | ADR 004 ruling (0005) |
| M2 | native client, official client checks both revisions (0004); library and expunge (0012, done) | MRTR (0011) |
| M3 | publish, browse, change, remove, conflict, restart | https (0013), reconfiguration, IPv6, expiry (0014) |

## Architecture

ADR 011 is **adopted**: [adr-011.md](../docs/adr-011.md). No ABI; models A, C and D open.
The refactor is done and the trial ADR 011 asks for has been run (one provider source as C,
D and A, two domains, hosted and m68k emulated): [evidence](research/2026-11-30-provider-cost.md);
what was learned, apart from MCP: [principles](../docs/operation-lifecycle.md).

## Issues

| ID | Title | Milestone | Status | Priority |
|---|---|---|---|---|
| [0001](issues/ISSUE-0001.md) | Portable protocol core | M0a | done (2026-12-07) | critical |
| [0002](issues/ISSUE-0002.md) | Request ownership state machine | M0b | done (2026-12-07) | critical |
| [0003](issues/ISSUE-0003.md) | Read-only server on hosted AROS | M1 | done (2026-12-07) | critical |
| [0004](issues/ISSUE-0004.md) | Official conformance tool and Inspector | M0a | done (2026-12-07; no full conformance claimed) | high |
| [0005](issues/ISSUE-0005.md) | subscriptions/listen versus ADR 004 | M1 | ready | high |
| [0006](issues/ISSUE-0006.md) | Choose a project license | none | done | high |
| [0007](issues/ISSUE-0007.md) | Compare with cMCP modules | M0 | backlog | medium |
| [0008](issues/ISSUE-0008.md) | m68k run-time cost | M1 | backlog | medium |
| [0009](issues/ISSUE-0009.md) | CAMD proof of concept | none | done (2026-12-07, superseded by ARDA and the ADR 011 trial) | low |
| [0010](issues/ISSUE-0010.md) | Tool security MUSTs | M1 | done (2026-12-07; LABPLAIN) | high |
| [0011](issues/ISSUE-0011.md) | Client multi round-trip requests | M2 | ready | medium |
| [0012](issues/ISSUE-0012.md) | Shared mcp.library and expunge | M2 | done (2026-12-07, internal library; ABI in 0030) | critical |
| [0013](issues/ISSUE-0013.md) | TLS for advertised endpoints | M3 | done (2026-12-06, hosted; limitations recorded) | critical |
| [0014](issues/ISSUE-0014.md) | DNS-SD gaps; publication and discovery through mcp.library | M3 | done (IPv6, several links, expiry left) | medium |
| [0015](issues/ISSUE-0015.md) | Architectural exercises for the provider contracts | none | done | high |
| [0016](issues/ISSUE-0016.md) | Evaluate application.library before any new registry | none | doing | high |
| [0017](issues/ISSUE-0017.md) | Refactor for the provider contract (R1 to R5, R7) | none | done | critical |
| [0018](issues/ISSUE-0018.md) | ARDA as the first use case of mcp.library | none | done (2026-12-06; limitations recorded) | high |
| [0019](issues/ISSUE-0019.md) | Transport consolidation: SSE, stdio, Exec, bridge and WS/WSS | none | stage D authorized; client SSE increment | medium |
| [0020](issues/ISSUE-0020.md) | TLS follow-ups: m68k, blocking, provisioning, packaging | none | backlog (after dual-era) | medium |
| [0021](issues/ISSUE-0021.md) | Dual-era MCP: 2025-11-25 and 2026-07-28, client and server | none | done (D0 to D3) | critical |
| [0022](issues/ISSUE-0022.md) | Dual-era follow-ups: deferred protocol limitations | none | backlog | medium |
| [0023](issues/ISSUE-0023.md) | OpenCode pilot phase 1 (O1 to O5) | none | done | high |
| [0024](issues/ISSUE-0024.md) | OpenCode pilot phase 2 (O6 to O10) | none | done (2026-12-07; limits recorded) | medium |
| [0025](issues/ISSUE-0025.md) | OpenCode pilot O5.1 | none | done | high |
| [0026](issues/ISSUE-0026.md) | OpenCode4Aros app: a second launch in one hosted boot | none | open | medium |
| [0027](issues/ISSUE-0027.md) | ardamcp: TLS, authentication, DNS-SD publication | none | done (2026-12-07) | medium |
| [0028](issues/ISSUE-0028.md) | Hosted AROS: "Insufficient randomness" once on a WebSocket mask | none | open (observation) | low |
| [0029](issues/ISSUE-0029.md) | Corrective step on Ash's validation of 410340a | none | done | high |
| [0030](issues/ISSUE-0030.md) | mcp.library: evolution and stabilization of the public ABI | none | A/B accepted, C in review | medium |
| [0031](issues/ISSUE-0031.md) | Evaluate OAuth authorization support (no commitment) | none | backlog | low |
| [0032](issues/ISSUE-0032.md) | Shared HTTP era probe optional node | none | corrected, independent SDK pending | medium |
| [0033](issues/ISSUE-0033.md) | mcpattach signal retained after SECONDS | none | candidate tested on hosted | medium |

## Pinned revisions

- MCP specification repository: `1f91d4918d3ac1bcba1ecfa06832c2ef1429994c`, `2026-07-28`
- Conformance tool: `@modelcontextprotocol/conformance` 0.2.0-alpha.12
- DNS-SD draft: draft-jakab-dawn-agent-discovery-mdns-01 (2026-10-28, individual,
  Informational, not endorsed by the IETF; expires 2027-05-01)
- AROS `upstream/master` read for the desk audit: `83004d5cc9f5b3703d531c26f421d45d7a35f9fb`
- JSONTestSuite: `1ef36fa01286573e846ac449e8683f8833c5b26a`
- cMCP v0.12.0 `68ebf1d070533189eab50be6e62b88a23322f5d4` read for ISSUE-0021 D0 (era modules, HTTP
  era gate, client modes, conformance); not run. Spec repository pinned at `e1effa02221f`.

## Evidence

- [M0a](research/2026-11-30-m0a-evidence.md), [M0b to M3](research/2026-11-30-m1-m3-evidence.md)
- [TLS evaluation](research/2026-11-30-tls-evaluation.md), [T1](research/2026-12-06-tls.md), [T2](research/2026-12-06-tls-t2.md), [T3](research/2026-12-06-tls-t3.md), [T4](research/2026-12-06-tls-t4.md), [T5](research/2026-12-06-tls-t5.md)
- [Upstream desk audit](research/2026-11-30-upstream-desk-audit.md)

## Next

Order set by the maintainer on 2026-12-05: **finish L5 and L6, then DNS-SD publication and
discovery through the library (0014), then the ARDA provider (0018), before TLS (0013).** ARDA is
the demonstrator; CAMD is kept only as the regression the library needs (`camdprov` in the trial of
ADR 011), with no further MIDI-specific testing.

1. ~~ISSUE-0012, the internal mcp.library~~: L1 to L6 done, in review.
2. ~~Generic DNS-SD publication and discovery through the library (0014)~~: done.
3. ~~ARDA provider (0018)~~: done (limitations recorded).
4. ~~TLS (0013)~~: done on hosted AROS (T1 to T5); follow-ups in ISSUE-0020.
5. ~~Dual-era support (0021)~~: done (D0 to D3), Claude Code's native client on AROS; follow-ups in
   ISSUE-0022.
6. Later, not conditions of it: questions left by L6 for the ABI and optimisation, **not
   reopening ISSUE-0012**: split the monolithic library (client apart, sessions and directory on
   demand; principle 22), keep a call's network across runs (2 to 4 ms per call on m68k), async
   calls ([L6](research/2026-12-05-l6-cost.md)); TLS follow-ups (0020), registration (0016), DNS-SD gaps (0014), MRTR (0011),
   real hardware (0008).

AROS-wide findings live in aros-matter (ISSUE-0010 application.library, 0011
entropy.resource, 0012 TCP keys, 0013 TIME_WAIT, two causes confirmed) and do not gate this project. They are paused as a front of their
own; what resumes them is in aros-matter ISSUE-0014.
