# Stage D stdio framing and direct peer evidence

The shared client code now encodes JSON-RPC independently of the HTTP
envelope and validates correlated responses independently of HTTP status.
The HTTP adapter still owns headers, authorization, mirrored values and
status rules. The stdio proof uses the existing MCP server dispatcher with
no mirrored header context. Both bindings use the existing strict UTF-8
and JSON parser and the same schema validator.

The private stdio framing layer borrows an input buffer from its binding.
It recognizes LF and CRLF, stops at one record, and reports the number of
bytes consumed. The caller can defer the remainder until admission permits
another record. Oversize input and interior CR terminate the stream. EOF
at a frame boundary is distinct from EOF with an incomplete message.
Outgoing formatting breaks outside JSON strings become spaces before the
terminating LF is appended. This keeps non-pretty and pretty-printed
arguments on the same path. The codec allocates no memory, opens no system
resources and owns neither reader nor writer.

## Reproduce

- `make test-stdio` exercises real subprocess pipes in both directions with
  both supported MCP revisions. It also covers CRLF and LF, multiple records,
  malformed UTF-8, truncated EOF, size limits and an invalid CR.
- `make test-stdio-sdk` exercises the legacy fixture as both client and
  server against the repository's pinned TypeScript SDK 1.32.2. The C
  client tests an echo result containing UTF-8 arguments. The SDK client
  also tests listing tools from the C server.
- Build with `tools/build-aros.sh OUT` and the same `cf305037ad` SDK source
  and native GCC toolchains used in stages B and C. Run the relevant
  [native runner](../../docs/test-benches.md) with
  `WORK tests/aros/stdio.script OUT --timeout 150`. The native fixture
  opens two DOS pipes and starts the two peers with redirected input and
  output. It does not start AROSTCP. Inspect `WORK/out/{modern,legacy}.log`
  for `client rc=0` and `WORK/out/{modern,legacy}.eof` for `EOF`.
  Hosted x86_64 and Amiberry m68k logged all four expected outcomes and
  empty server stderr.

## Lifecycle boundary

This increment tests direct native pipes with separate processes and
sequential calls to a static fixture provider. It leaves library-managed
stdio endpoint and client execution, subprocess supervision, request-scoped
cancellation, admission under saturation, and child failure qualification
open. Public experimental vectors are unchanged.

At the tested AROS source revision, `workbench/c/shellcommands/Pipe.c`
opens `PIPE:*`, resolves the name with `NameFromFH`, and opens the reader.
The fixture follows that mechanism. The async shell receives ownership of
its handles via `SystemTagList`; the synchronous caller closes its own
endpoints. This demonstrates orderly EOF when the writer closes.
In `workbench/fs/pipe/pipesched.c`, the handler keeps data buffers and DOS
packets while queued, returns pending reads at writer EOF, and fails
pending writes after the reader goes. Its dispatch table lacks
`ACTION_WAIT_CHAR` and a generic abort for pending pipe requests.

For library integration, qualify a bounded I/O lane with separate progress
for inbound messages and provider execution. A DOS packet implementation
can use a private reply port to keep reading/writing state observable.
A blocking helper process confines synchronous I/O and adds stack and
task ownership costs. Both require a handle-specific way to drive EOF or
return queued requests on shutdown. Closing an opposite owned end can
provide that guarantee for a cooperative pair. Borrowed handles and an
uncooperative child require an explicit quiescence contract before either
design may reclaim buffers, handles or ports. A logical cancel should
release the caller's result wait and preserve underlying I/O ownership
until return. Test these cases before exposing the native transport API.

[Stage D acceptance plan](../../docs/client-execution-and-transports.md#stage-d-bindings-and-qualification)


## DOS packet lifecycle and shared dispatch

The native peer now submits `ACTION_READ` and `ACTION_WRITE` via `SendPkt`
on its DOS pipe handles. The private DOS adapter supports one outstanding
packet per lane and multiple lanes on the owner's reply port. The submitter
retains the packet, buffer, submitted handle and port until the exact reply
has been taken. The port carries DOS I/O completion. The MCP transport
payload is still the stdio byte stream.

The native lifecycle test puts an empty read and a saturated write on
different pipes sharing the same reply port. A FIFO control packet proves
the handler has seen both. Queuing another request on either live lane is
rejected. Closing the opposite writer returns EOF to the pending read.
Closing the opposite reader returns a partial pending write, then a fresh
write reports `ERROR_OBJECT_NOT_FOUND`. The test checks the port is drained
and compares the owner's Exec signal allocation mask after each of ten
port creation and disposal cycles. The fixture uses owned `PIPE:` handles;
this evidence does not cover an arbitrary inherited DOS handler. AROS
`rom/dos/abortpkt.c` documents and implements `AbortPkt` as a no-op at the
tested revision. The shutdown strategy depends on obtaining packet replies,
including when logical cancellation has already completed.

The HTTP worker and stdio fixture share `mcp_dispatch` for the pooled
request lifecycle. It handles the worker's cancellation token, request ID
and era, synchronous turns, deferred completion and worker reference
release. Framing, scheduling I/O, and sending the answer stay in the binding.
The stdio fixture runs one slot sequentially with the same dispatcher; it
provides no evidence yet for MCP cancellation while a provider is executing.
The existing HTTP metadata checks and status mapping remain in their existing
paths.

The final hosted x86_64 and m68k runs passed 150 lifecycle checks each, in
addition to both MCP era exchanges and clean EOF. Use the same
`stdio.script` native command above and inspect `WORK/out/pending.log`.
Host `test`, `test-era`, `test-hub`, `test-stdio-sdk`, `check-noalloc` and
`check-plain` also passed.
The integration still needs a library-managed I/O owner, shared worker
admission, process supervision, protocol cancellation and close/quiescence
tests for retained resources.
