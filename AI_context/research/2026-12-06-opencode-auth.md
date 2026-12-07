# OpenCode authentication: direct mode and the bridge's link (2026-12-06)

Evidence against the pinned engine v2.4.5 binary, `tests/opencode/auth_check.py` (host, run by
`run_bridge.sh` with `CHECK=auth_check.py`, `AUTH_PROBE_TOKEN`, and `OC_MCP_JSON` for the
`opencode.json` case). Sources: the OpenCode documentation (opencode.ai/docs/mcp-servers and
/docs/server), and the O1 static contract
([note](2026-12-06-opencode-client-mcp-contract.md)), which this confirms and extends.

## 1. Direct mode: the engine as client of an AROS endpoint

Summary: the engine sends a static `Authorization: Bearer` header, configured in `headers` with
`oauth: false`, on every request, in every era. Details and the design consequences are in
[ADR 015](../../docs/adr-015.md) ("Evidence from the engine").

- `{env:NAME}` works in `opencode.json`, and not in a server added at runtime.
- A wrong token stops at the first request (`needs_auth`) without OAuth discovery.

## 2. The bridge's link to the engine: alternatives to Basic with the password

| Mechanism | What the engine does (verified) | What AROS must hold | Assessment |
|---|---|---|---|
| Basic `opencode:PASSWORD` (today) | 200 | the server password | Works. The password crosses every handshake; plaintext without WSS |
| `auth_token=base64(opencode:PASSWORD)` in the query | 200 | the server password | Same secret, now in a URL (logs, proxies): worse; not to use |
| `Authorization: Bearer PASSWORD` | 401 | — | Not supported |
| Client-MCP ticket: `POST /api/experimental/client-mcp/token?name=&location[directory]=` with `x-opencode-ticket: 1` | Minting needs the normal credential (401 without; 403 without the header). Answer `{ticket, expires_in: 60}`. The WebSocket opens with `&ticket=` alone (101). Single use (403 again), bound to the name (403 for another) | the credential that mints, Basic or a session token | The upgrade carries no credential. The mint request still does, so this alone keeps no secret off AROS. Useful with a session token, and to keep long-lived credentials out of the WebSocket URL and headers |
| Pairing: `POST /api/pair` (with a credential) gives `{code, expires_in: 300}`; `GET /auth/connect/CODE` with `Accept: application/json` gives `{token}` without any credential | Redeemed once (401 "expired or already used" again). The token works **as the Basic password**, including for the client-MCP WebSocket (101). As Bearer: 401 | a session token, not the server password | The real alternative. Someone on the engine side makes a code, AROS redeems it once and keeps only the token |

Session token observations:

- Its form is `EXPIRY.SIGNATURE`. The prefix 1799192362 is 2027-01-05, 30 days after issue.
  That expiry is inferred from the form, not from documentation.
- Revocation was not tested; changing the server password probably invalidates it, as for file
  tickets (documented in summaries only).

### Proposed for the bridge (not implemented)

1. **Pairing first.**
   - `mcpattach PAIR code` (or a field in the app's Status window) redeems the code once.
   - The token is stored where the user decides: ENVARC: or a file with owner-only protection
     bits, never in the log.
   - From then on, Basic `opencode:TOKEN`. The server password never reaches AROS. A 401 later
     means "pair again", not "retry".
2. **Ticket per connection,** optional, on top: mint with the token, then open the WebSocket
   with `ticket=`.
   - It keeps the token out of the upgrade request, which matters if a proxy logs URLs or
     headers there.
   - It adds a request per reconnect, within the 60 s TTL.
   - The port's `oc_ws` already supports extra query and headers.
3. **Basic with the password** stays for the lab.

Both mechanisms are on the engine's experimental surface (`/api/experimental/...`, pairing): pinned
to v2.4.5, checked by `auth_check.py`.

## Results (2026-12-06)

`auth_check.py`, both parts together: 26 passed, 0 failed.

- **Direct:** three settings with a literal Bearer, `{env:}` in `opencode.json`, a wrong token
  and a missing one.
- **Engine:** Basic, `auth_token`, ticket, pairing.
