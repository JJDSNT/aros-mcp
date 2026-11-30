# Provider model (background of ADR 011)

The decision is in [adr-011.md](adr-011.md). This page fixes vocabulary and what must
stay possible. It chooses no mechanism and asks for no framework.

## Vocabulary

| Concept | Is | Is not |
|---|---|---|
| Provider | A set of capabilities (tools, resources, prompts) and the code that answers for them, owned by whoever owns the semantics | a library, a process or a network service by definition |
| Endpoint | Where MCP is spoken: identity, exposure policy, authorization, limits, optional publication | a provider |
| Transport | How bytes reach an endpoint | policy |

**Aggregation** puts several providers behind one endpoint. It is mechanical:
naming, listing, dispatch, policy. **Composition** gives meaning to several
capabilities used together. It belongs to the host or agent: in the MCP
architecture the host coordinates clients, each client talks to one server, and
servers cannot see into each other. An endpoint that aggregates must not compose,
and providers do not call each other through it. Subsystems go on cooperating by
their native APIs; the rule is about MCP only.

Common identifiers (the same cluster, port or session named alike by several
providers) make composition possible without coupling providers.

## Models that must stay possible

| | Model | For | Against, as known |
|---|---|---|---|
| A | One MCP server per provider | closest to MCP, independent | about 320 KB of buffers each today; one port and policy each |
| C | Endpoint with providers in other tasks | one policy, providers come and go | needs deferred answers and an outcome for a provider that vanished |
| D | Endpoint that loads provider modules | no extra task, on demand | shares the endpoint's process and fate |

Model B, one monolithic system server owning every domain, is rejected: it
couples all domains. (The letters follow the discussion of 2026-11-30.)

Open: which of A, C and D suits which kind of component. No association between
subsystems and modules, or applications and ports, is assumed. It must come out
of the investigation of native AROS mechanisms (ISSUE-0016) and of the exercises
(ISSUE-0015). Central daemon, extra registry and activation are hypotheses.

## Levels that are often confused

| Level | Candidate mechanism |
|---|---|
| Installed but not running | unknown |
| Running locally | unknown; `application.library` to be evaluated first |
| Offered by an endpoint | `tools/list` and its siblings |
| Endpoint present on the network | DNS-SD, decided by the endpoint's owner |

DNS-SD announces endpoints, never single tools or providers. ARexx can be looked
at both ways: a source of capabilities, only with explicit descriptors since its
commands are untyped strings; and a consumer, scripts calling MCP tools.

## What the code of 2026-11-30 (`d3fba0c`) would prevent

Items 1, 2, 3 and 6 were worked on since; see AI_context/issues/ISSUE-0017.md. What else ties
capabilities to the protocol: [capability-layer.md](capability-layer.md).

| # | Limit | Where |
|---|---|---|
| 1 | One loop per program; platform state in statics | `src/net/mcp_loop.c`, `src/net/plat_aros.c` |
| 2 | Tools fixed before start, copied to workers, no removal, no reference while in use | `mcp_server_add_tool`, `mcp_loop_run` |
| 3 | Handlers are synchronous; no deferred answer, no "provider gone" outcome | `mcp_tool_fn`, `mcp_pool` outcomes |
| 4 | Handler does not know the caller | `mcp_tool_fn` |
| 5 | Tools only; no resources | core |
| 6 | `tools/list` is one page and must fit the 16 KB answer | `do_list` |
| 7 | Changes are seen only by asking again; notification needs SSE (ISSUE-0005) | ADR 004 |
| 8 | Closed schema subset, and `x-mcp-header` refused, for every provider | `mcp_schema` |
| 9 | Nobody owns the tool name space | core |
| 10 | A request body is limited to 16 KB, with no path for bulk data | `MCP_LOOP_BODY` |

Item 3 adds an outcome to the M0b state machine, so M0b is not fully neutral to
this decision.

## Consequences if adopted

- Items 1 to 3 are refactored before the shared library (ISSUE-0012).
- The public API is not stabilised until every exercise can be expressed without
  a special case for one domain.
- The library stays free of domains. ADR 010 applies to every domain project.
- `tests/poc/camd` is a proof of concept and no precedent.
