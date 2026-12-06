# Era observability (ADR 014): evidence

Date: 2026-12-06. Decision: [ADR 014](../../docs/adr-014.md). Context: ISSUE-0021 (dual era),
ISSUE-0023 (O4).

## Gap found

O4 had to show that the engine's `auto` setting negotiated the modern era with an AROS endpoint,
after the query-path fix. Neither side could say:

- the engine's log has no era;
- our server classified each request and forgot it;
- our client kept the era in use, but not why, and not whether it fell back.

The first proof was indirect: a `NOLEGACY` endpoint, against which only modern can work.

## Implementation

Files:

- `src/core/mcp_server.[ch]`: `MCP_SEEN_*` through `mcp_token.era`;
- `src/net/mcp_loop.[ch]`: the job's classification, `n_modern`, `n_legacy` and `n_version`
  counted with `n_done`;
- `src/net/mcp_call.[ch]`: `why`, `fallbacks`, the probe's status and code, `resets` with reason,
  status and code;
- `src/lib/mcplib_ep.c`, `mcplib_call.c` and `mcplib_priv.h`: `MCPE_MODERN`, `MCPE_LEGACY`,
  `MCPE_VERSION_REFUSED`, and `MCPQC_ERA_WHY` to `MCPQC_RESET_CODE`;
- `src/app/mcpserver.c`: an `eras:` line at stop;
- `src/app/mcpcall.c`: an `ERAWHY` line with `MCP_SHOWERA=1`;
- tests: `tests/host/era_client.c`, `era_client_check.py`, `posix_server.c`,
  `tests/opencode/direct_check.py`, `tests/aros/ocdirect.script`.

No new allocation, lock or atomic.

## Results

| Bench | Result |
|---|---|
| `make test` (core regression after the change) | 14 suites, 0 failures |
| `make test-era`: `era_check.py` (SDK clients against `posix_server`), `era_client_check.py` under ASan, then under TSAN | rc 0, 166 PASS, no sanitizer report |
| Hosted AROS O4 (`ocdirect.script`, engine v2.4.5) | 37 passed, 0 failed |
| m68k cross-compile (`tools/build-aros.sh`, b35 gcc 6.5, the mcpmaster m68k SDK) | Clean, `mcp.library` 155 KB; not run |

New checks in `era_client_check.py`:

- **Dual server.** Auto gives `why discovered`, 0 fallbacks, probe 200 with no code; configured
  modern and configured legacy give `why configured`, 0 fallbacks. The server's counters: both
  eras served, 0 version refusals, `done >= modern + legacy` (notifications are answered but are
  not requests).
- **Modern-only server.** Auto gives `discovered`. Configured legacy is refused, and the server
  counts exactly 1 version refusal (the `initialize`) and 0 legacy.
- **Legacy stub.** The probe answered `400plain`, `404` or `405` gives a fallback with reason
  `http`; `200err` (-32601) gives reason `error`. `400json` gives reason `http` as well: its error
  carries `id: null`, which is not an answer to the probe. In every case the fallback is counted
  once over three runs, with or without a session and SSE.
- **A probe answered 500, or -32022 naming only 2026-07-28.** No era and no fallback; the status
  is kept.
- **Expired legacy session.** One reset, reason session, HTTP 404; the fallback count stays 1.

Host `mcpcall` against `posix_server`:

```
ERA modern probes 1 inits 0
ERAWHY configured auto why discovered fallbacks 0 probe 200/0 resets 0 last 0 0/0
ERA legacy probes 0 inits 1
ERAWHY configured legacy why configured fallbacks 0 probe 0/0 resets 0 last 0 0/0
server: loop rc=0 done=5 ... modern=2 legacy=2 version=0
```

That is `done = 2 + 2 + 1` notification (`notifications/initialized`).

### O4 on hosted AROS

One endpoint per engine setting, so each counter belongs to one setting:

| Endpoint | Setting | modern | legacy | version refused |
|---|---|---|---|---|
| 8765, dual-era | legacy | 0 | 7 | 0 |
| 8767, dual-era | auto | 6 | 0 | 0 |
| 8768, dual-era | 2026-07-28 | 6 | 0 | 0 |
| 8766, `NOLEGACY` | auto, then legacy (control) | 3 | 0 | 2 |

On an endpoint where legacy would have worked, `auto` sent no legacy request at all: it
negotiated modern. The independent `NOLEGACY` check is kept, and agrees:

- auto connects and answers there;
- legacy is refused with -32020, and the endpoint counts it under version refused, never served.

The counters also made visible something not looked at before. In the O3 and app benches, the
bridge calls the native endpoint in the legacy era (`eras: modern 0 legacy 12`). That is its
default `ERA`: the engine's client-MCP route is legacy, and the native results pass through
unchanged.

## Limits

- Counts per endpoint run; per call on the client.
- Readers on another task may see a value one request old.
- m68k compiled, not run.
