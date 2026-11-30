# Is this an MCP server, or something an MCP server uses?

An assessment asked for on 2026-11-30, from the code and the ADRs. **No refactoring follows
from it**, and no decision is made here.

The reading to assess: what is being built is native infrastructure for *exposing
capabilities* of AROS, independent of how a provider is deployed and possibly of the access
protocol; MCP would be one consumer of it.

## Verdict

Half of it already holds, by measurement; half does not.

- **Independent of deployment: yes**, for two providers that only offer tools. One source as
  task, module and own server gave the same answers, and the same counts of what was
  cancelled, recovered and held (`tests/poc/providers/trial.py`).
- **The life of an operation is independent of MCP: yes.** `mcp_pool.c` and `mcp_prov.c`, sessions,
  accounts and quarantine included, compile with the whole protocol replaced by one line,
  `typedef struct mcp_tool mcp_tool;`. They need nothing from JSON, schema, server or HTTP.
- **What a capability *is*, is not.** Its description and its values are MCP's: a name, text, a JSON
  Schema in a closed subset, arguments and answers as JSON, an error flag.

So there is a neutral *lifecycle* and an MCP-shaped *contract of meaning* on top. Calling the
whole protocol-independent would claim what was not tried: there is one protocol.

## Couplings, by how much they would matter

| # | Coupling | Where | Contradicts the reading? |
|---|---|---|---|
| 1 | a capability is described by `mcp_tool` | `mcp_prov.h`, as an opaque pointer | in meaning, not in code |
| 2 | arguments and answers are JSON text, and a provider must parse and write it | both providers include `mcp_json.h` | **yes**: another protocol would inherit JSON, a typed ARexx or BOOPSI-like one would convert twice |
| 3 | validation happens before the provider, by a JSON Schema subset | `mcp_server.c` | partly: a property of the capability, stated in a protocol's language |
| 4 | an answer is a value or an error text; `read_only` the only effect declared | `mcp_pcall`, `mcp_tool` | ADR 011 (7) already asks for declared effects |
| 5 | tools only: no resources, no events | core | yes for "capabilities of AROS"; known (provider-model, item 5) |
| 6 | the directory writes the MCP list and its cursors itself | `mcp_host.c` `list()` | yes: naming and admission are neutral, the writing is not |
| 7 | names are one flat space in MCP's syntax | `mcp_tool_check` | mildly |
| 8 | the outcome and effect of a failed call are turned into JSON-RPC in the loop | `mcp_loop.c` | no: that is an endpoint's work |
| 9 | headers: the pool includes `mcp_server.h` | `mcp_pool.h` | no: nothing of it is used; shown above |
| 10 | the names, `mcp_*` | everywhere | no |

The test of the reading would be a **second, unlike consumer**: a native one, in the same machine,
without HTTP and without JSON-RPC. ISSUE-0012 (L3) meets a little of it: a provider talking to
the library by vectors. If that forces 2 or 6 apart, it will be for a reason; until then
separating them would be guessing at the second case from the first.

## What it changes now

Nothing in the code. In the library's plan, one thing to keep in mind, at no cost: what is
internal and neutral (pool, sessions, accounts) is not given a name or a vector that
says MCP, as long as no ABI exists.

ADR 011 (9, 10) and R17 already say protocol, provider interface and capabilities evolve
apart and the library holds no domain; none of that is contradicted, and 2, 3 and 6 are
where it is not *yet* so.

# Deadlines told to a provider

| | Who decides | What it does | Where |
|---|---|---|---|
| what is left (`left_ms`) | endpoint | informs; nothing happens by it | given with the call |
| timeout | endpoint | one terminal outcome of the request | loop, pool |
| cancellation | client or endpoint | the same, and the provider is told | `wake()`, `mcp_prov_wanted()` |
| quarantine | accounting | counts what is out though nobody waits | ledger |

Implications, and what was chosen (internal, revisable):

1. **A duration, not a time.** An absolute deadline needs a clock both share; tasks share
   `GetUpTime()`, machines do not. A duration runs from the moment it is given.
2. **What is left, not the limit.** The first version told the limit; a call that had queued
   3 of 4 seconds was told 4. Now the queue is deducted, and a test says so. It still does
   not count the time until the provider takes the call.
3. **Optional both ways.** 0 is "not known"; a provider may ignore it. Ignoring it costs nothing
   that a timeout did not cost before.
4. **It settles nothing.** A call answered after it is late like any other; one not returned is
   in quarantine like any other. Knowing the deadline gives no right and takes none.
5. **It does not help what cannot be withdrawn.** An ARexx message sent with 4 s left is still
   the application's afterwards. The provider that can use it is the one that waits.
6. **Both paths.** A plain tool gets the same number in its token, or the two would mean
   different things. Cost: 4 bytes a slot, one read of the clock for each call served.
7. **Not done, and not implied:** asking for more time, progress that extends it, deadlines of
   clients (MCP has none on the wire).

## Which clock

`timer.device` `GetUpTime()`, by its autodoc not settable and usable anywhere; what AROSTCP,
mdnsd and posixc's `CLOCK_MONOTONIC` use. Nothing of ours is added to it. `ReadEClock()` is the
same source in another unit, with a division of 64 bits for each reading on 68000;
`GetSysTime()` and `DateStamp()` can be set. Measurements: see the evidence. Kept in 32 bits of
milliseconds, compared by signed difference: it comes round after 49.7 days, and any limit
under 24.8 days is safe across that (tested at, around and between the edges).
