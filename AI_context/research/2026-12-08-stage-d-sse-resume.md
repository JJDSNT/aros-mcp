# Stage D first increment: legacy SSE client resumption

An established legacy Streamable HTTP request can recover its result after a
closed POST stream with a committed event ID. The client uses one GET at the
same origin and path with the negotiated version, session and credentials. It
honors `retry:`, cancellation and the original absolute deadline. It retains
the original JSON-RPC ID and applies the existing response validation. A GET
refusal classifies the original operation's effect as unknown. This path
adds no application POST and does not apply to modern Streamable HTTP.

The cursor is committed at the end of an event. The header-safe subset is
visible ASCII, at most 128 bytes. EOF halfway through the next event keeps
the previous committed cursor. Each HTTP response is independently subject to
the existing 4 MiB body bound and caller response/node capacities. Resume state
is stack-owned for one established legacy exchange. A retry occupies the
existing execution worker and holds no POST socket during the delay. Worker
occupancy and stack high-water under many concurrent interrupted streams
remain qualification items. The experimental public vectors and layouts are
unchanged.

## Evidence

- Host `make test test-era test-hub` completed with zero failures, including
  632 client parser checks. The network fixture checks the committed cursor,
  one POST and one GET, refusal on the GET, and cancellation or expiry before
  the retry delay elapses. The era and hub suites include ASan/UBSan and TSAN
  runs. Use the repository's existing SDK fixture setup for `test-era`.
- Official `sse-retry` passed 3/3 with the pinned conformance tool
  `0.2.0-alpha.12`: GET after graceful closure, retry timing, and
  `Last-Event-ID`. Run from the repository root:

  ```sh
  make build/mcpcall
  npm exec --yes --package=@modelcontextprotocol/conformance@0.2.0-alpha.12 -- \
    conformance client --command 'python3 tests/host/conformance_client.py build/mcpcall' \
    --spec-version 2025-11-25 --scenario sse-retry --output-dir build/d-sse-official
  ```

- The AROS hosted x86_64 and m68k plaintext native runs used the matching
  `cf305037ad` SDK source and GCC builds from the C benches. Both received
  `RESULT` with the fixture counter at one. The peer observed precisely one
  `tools/call` and one resume GET per run. Use `tools/build-aros.sh OUT` and
  the [native bench setup](../../docs/test-benches.md), then invoke the
  corresponding runner with:

  ```text
  WORK tests/aros/sse-resume.script OUT/lib --no-gate --timeout 150 -- python3 tests/aros/sse_resume_host.py
  ```

  The fixture writes a trigger after AROSTCP starts and checks both the peer
  counters and guest output. The host command starts before the guest submits
  its outgoing request, so the usual incoming MCP gate is inapplicable.

Server-side resumability, legacy explicit remote cancellation and unsolicited
GET/reverse traffic remain open. Modern notifications and subscriptions,
MRTR, stdio, Exec, the compatibility bridge and WS/WSS are still stage D work.
There is no additional SMP, TLS, independent SDK or stack high-water
qualification in this increment. The [stage D ledger](../../docs/client-execution-and-transports.md#stage-d-bindings-and-qualification)
retains these items and the preexisting m68k memory plateau issue.
