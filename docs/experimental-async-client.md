# Experimental native HTTP async client

Scope is the aros-mcp stage B implementation and its test profile. Pin the
matching source, header, binary and AROS SDK. Existing vectors 1–53 keep their
numbers. Revision 0.7 adds private vectors 54–59. A revision check is an entry
guard alongside the exact artifact and SDK fingerprint.

| Vector | Inputs and result |
|---|---|
| 54 `McpAsyncCreate(tags)` | Copy peer/size configuration using the `MCPC_*` tags and accept one borrowed owner wake bit via `MCPA_AsyncWake`. Return a context or NULL, with a static explanation via `MCPC_Error`. |
| 55 `McpAsyncSubmit(ctx, request, &id)` | Copy method, optional tool and arguments. `MCPR_OK` admits one operation and writes its 64-bit identity, scoped to this context. Refusals leave no completion. An active or retained operation consumes the sole credit. |
| 56 `McpAsyncCancel(ctx, &id)` | Return 1 if cancellation wins for the named operation. A repeated, stale or post-decision cancel returns 0. Before the first attempted invocation write the effect is none. After that boundary, cancellation conservatively reports unknown. |
| 57 `McpAsyncTake(ctx, &result)` | Return 1 once when an operation has reached local quiescence and lend the answer. The result includes ID, local outcome, effect, JSON-RPC kind, HTTP status and optional answer bytes. Return 0 when there is nothing to take. |
| 58 `McpAsyncRelease(ctx, &id)` | Release a taken result using its identity, and return the credit. Any borrowed answer pointer expires at release. |
| 59 `McpAsyncClose(ctx)` | Stop admission and request cancellation. Return 0 while the worker or result storage remains, 1 on destruction, and −1 for an invalid owner. Drain and release any accepted operation, then retry close. |

Include `src/lib/mcplib_priv.h` with `MCP_VIA_LIB`. The existing macro convention
binds to `McpLibBase` in lexical scope. A sibling library can give its wrapper a
local `struct Library *McpLibBase = explicit_base;` and avoid a process-global
base, as with the existing vectors. Build and run only with a matching SDK and
base convention. No packaging, header or vector stability promise applies yet.

The creating task owns the context and keeps `mcp.library` open until successful
close. Allocate a wake bit on that task, register it at creation, and retain the
bit until every borrower has successfully unregistered or closed. A shared
owner bit can serve several contexts and an inbound provider session. Publish
happens before wake. Drain all relevant sources after each wake and before a
wait. Occasional extra wakes are allowed. The worker owns progress, including
HTTP setup, socket/timer use, cancellation and cleanup.

One configured peer and one operation/result credit are deliberate stage B
limits. Use separate contexts for independent peer progress. The library
admits up to eight contexts per base. Each reserves a 64 KiB worker stack, call
buffers sized by the tags, bounded input storage, and a clock request. The
worker allocates its own signal and obtains native networking for a run only.
Sync-only library and endpoint users allocate no async objects, worker stacks,
ports or signals. The library image still contains the async code segment.

Request byte bounds are 63 for method, 127 for tool and 8,192 for arguments.
Supply finite, NUL-terminated inputs and choose `MCPC_Request` large enough for
the wire message with framing. The monotonic timeout is charged at admission
and includes scheduling, setup, TLS and protocol exchanges. The maximum is
24 hours. A timeout or cancellation does not retry the invocation. Protocol
read-only era fallback follows the existing synchronous implementation.
Verified TLS is required for an async Bearer credential, except for the
explicit `MCPA_AsyncLabAuth` laboratory option.

The stage B build deliberately refuses async creation on a multi-CPU AROS
profile or without task-removal notification. Forbid is CPU-local on SMP and
the task notification and worker termination proof must be requalified there.
On a removed owner, the hook revokes its wake, allows already active work to
drain and keeps owner-affine resources pinned. An abnormal removal of a worker
or process may leave bounded pinned state. Keep normal join/close ordering and
use diagnostics `MCPQ_ASYNC` and `MCPW_ASYNC` to identify an expunge hold.

For the D4 prototype, the inbound provider retains its loan around an
independently admitted outbound operation. Keep session generation/serial
separate from the outbound context/ID, continue draining provider and async
notifications, and return the loan once. See the native
[fixture](../tests/aros/asynctest.c) and the [architecture plan](client-execution-and-transports.md).
