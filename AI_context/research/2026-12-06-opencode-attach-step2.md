# OpenCode pilot, step 2: the attachment checked against the running engine

2026-12-06. Follows the [step 1 contract](2026-12-06-opencode-client-mcp-contract.md). The
attachment run against the pinned engine binary with a diagnostic responder on the host;
**33 checks, 0 failures, in three consecutive runs** (the last through `make test-opencode`).

## Bench

- Engine: the official `opencode` v2.4.5 binary (`opencode-linux-x64.tar.gz`, sha256
  `51a439e5…40fdff`), `opencode serve` on 127.0.0.1:4096 with a throwaway password and fresh
  HOME/XDG directories (no user configuration or state read or written). Run with the maintainer's
  authorization.
- Model: `tests/opencode/fake_llm.py`, a deterministic OpenAI-compatible endpoint that the engine
  reaches through its built-in `@ai-sdk/openai-compatible` provider (nothing installed). It answers
  with one `execute` call whose script calls the tool, then echoes the tool result. This makes a
  `tools/call` happen without a real model.
- Responder: `tests/opencode/attach_responder.py` (Python, `websockets` 17.4 in `build/oc-venv`),
  two read-only tools (`fixed_volumes`, `error_tool`; a third, `late_tool`, after
  `list_changed`).
- Checks: `tests/opencode/pilot_check.py`; runner `tests/opencode/run_pilot.sh`;
  `make test-opencode OPENCODE=path/to/opencode`.

## Confirmed (PASS)

- Upgrade with Basic credentials. The engine sends `initialize`, then `notifications/initialized`,
  then `tools/list`, in that order. `initialize` offers **2025-11-25**, there is no
  `server/discover` probe, and the client is `opencode 2.4.5` with capabilities
  `elicitation {form, url}` and `roots`.
- One `tools/call` per model call. `_meta` carries `ai.opencode/sessionID`, equal to the session,
  and a `progressToken`. Arguments pass through as given, and the result reaches the session.
- **Attachments are absent from `GET /api/mcp`.**
- A malformed frame leaves the connection open, and later calls still work.
- `notifications/tools/list_changed` makes the engine send `tools/list` again; the new tool is
  callable and the catalog grows.
- **Stacking**: a second attachment under the same name serves the calls. When it closes, the
  engine relists the earlier one, which then serves again. Two different names coexist in one
  location.
- A 6 s call completes.
- **Removal**: once the socket closes, the name leaves the catalog offered to the model.
- **Lost connection during a call**: the call was delivered once. A responder that reconnects under
  the same name received **no replay** within 4 s.
- Authentication:
  - No credentials, or a wrong password: 401.
  - The `auth_token` query: accepted.
  - An `Origin` of another host: 403. The engine's own origin: accepted.
  - A ticket: accepted. A ticket used a second time: 403. A ticket used under another name: 403.

## Observed (recorded, not asserted)

1. **The engine offers MCP tools to the model through Code Mode**, not as separate function tools.
   - The model sees one `execute` tool, which runs JavaScript in a sandbox and calls
     `tools.<name>.<tool>(input)`.
   - The system prompt's catalog lists `arostest (2 tools, none shown)`; the model finds the
     signatures with `search`.
   - A tool marked `readOnlyHint` or `idempotentHint` is treated as safe to repeat (`codemode:
     {idempotent: true}` in `tool/mcp.ts`).
   - Consequence for AROS tools: names and descriptions must work as Code Mode paths and search
     text, and the read-only and idempotent annotations matter.
2. **No `ping`** from the engine during a 6 s call.
3. **Interrupting the session sends `notifications/cancelled`** with
   `{requestId, reason: "AbortError: The operation was aborted."}`, and the session records the tool
   as `aborted` ("Tool execution interrupted"). The step 1 question is now settled: an AROS
   responder will receive cancellations and must map them to the native call's cancel, with effect
   unknown.
4. **A call lost with its connection is reported to the model as `Unknown tool
   'arostest.fixed_volumes'`**, the same text as a tool that never existed. The engine does not
   tell the model that the effect is unknown. The pilot's requirement to keep an unknown effect
   distinct can therefore be met only on the AROS side (its own log and outcome), not in what the
   model sees. This is an upstream behaviour, recorded, not reported.
5. `isError: true` reaches the script as a thrown `Error` with the tool's text. The `execute` tool
   itself completes, carrying that text.
6. The ticket answer is wrapped as `{location: {directory}, data: {ticket, expires_in: 60}}`.
7. No permission prompt for the attached tool under the default `build` agent: the engine's
   `permission.assert` allowed it. Session or agent rules can narrow this.

## Not covered yet

- The 10-minute execution timeout for attached tools (too long for this bench).
- wss/TLS, a Location other than the engine's working directory, and the reconnect backoff of a
  real client.
- **The AROS side**: an `oc_ws`-based responder in an AROS program, a native tool through `Call*`
  over loopback, and the result visible in Zune (pilot steps 2 and 3 proper). The host responder
  here is the diagnostic milestone the pilot document names, not the delivery.
- The independent control over direct Streamable HTTP (pilot step 4) has partial evidence already:
  Claude Code against the AROS endpoint (ISSUE-0021 D3). It has not yet been run with OpenCode's
  configured-server path.
