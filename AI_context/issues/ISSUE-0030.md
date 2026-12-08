---
id: ISSUE-0030
title: "mcp.library: evolution and stabilization of the public ABI"
status: review
priority: medium
type: design
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-08
blockers: []
depends_on: [ISSUE-0012]
---

# Why

ISSUE-0012 closed with the library as an internal, unstable interface: L1 to L6 done, and no
public header or version promise. L6 and the later work left questions that a public ABI must
answer. This issue gathers them. **It takes no architectural decision in advance**: each point is
to be judged from real consumers, as the maintainer's guideline 6 of ISSUE-0012 asks.

# Original points to settle

- **Modularization:** the library is monolithic, so a plain program pays for code it does not use
  (principle 22, [L6](../research/2026-12-05-l6-cost.md)). Whether, and how, to split it:
  endpoint, client, sessions, discovery, TLS (`mcptls.library` is already apart).
- **Asynchronous calls:** today one owner task runs a call, and others cancel it. The question is
  whether an asynchronous form is needed, judged from consumers: `mcp_hub` and its workers, the
  OpenCode bridge, aros-agents.
- **Client cost per call:** 2 to 4 ms more on m68k, from the per-run `plat_init` (L6).
- **Publication through the library:** done in ISSUE-0014. Its vectors are part of what is to be
  stabilised.
- **Calling convention:** TagItems for creation, plain vectors for the rest. This is internal and
  revisable (ISSUE-0012, choice 4).
- **Lifecycle contract:** the two cases L5 states as not recoverable, and what the public header
  must say about them.
- **What is neutral inside** gets no MCP name in a vector
  ([capability-layer.md](../../docs/capability-layer.md)).
- **Versioning and compatibility:** library version, header, deprecation, and the SDK-specific
  builds (task-spinlock and task-nospinlock, `tools/aros-build-id.sh`).
- **More transports:** [ISSUE-0019](ISSUE-0019.md), if they touch the ABI.

# Evidence to start from

ISSUE-0012 (L1 to L6), ISSUE-0014, ISSUE-0013 (T3), ISSUE-0021, the consumers built over the
library (ARDA, `mcp_hub`, the OpenCode bridge and app), and Ash's validation (Clang, two SDKs,
the ABI checks).

# Not now

A and B are authorized. Review B before C. Public ABI stabilization follows the later acceptance gates.

# Approved direction (2026-12-08)

The [joint architecture proposal](../../docs/client-execution-and-transports.md) evaluates
the existing vectors, native completion mechanisms and cost of incorporating the hub.
The proposed first delivery reuses the hub's execution experience for a bounded,
optional MCP-owned HTTP client. It preserves the synchronous path and defines retained
results, owner-task wake and drain, and quiescence before disposal. The managed catalog
and reconnect policy follow over the same execution path.

ISSUE-0019 supplies transport requirements to the provisional contract before public
ABI selection. D4 can resume after the single-peer HTTP composition gate and review
of the pinned experimental SDK. The other bindings and public ABI stabilization can
follow. Evaluate publication, plaintext enforcement, SDK compatibility and packaging
as recorded in the proposal. The two Ash findings are tracked independently in
[ISSUE-0032](ISSUE-0032.md) and [ISSUE-0033](ISSUE-0033.md).

# Log

- 2026-12-07: created at the maintainer's request, at the close of ISSUE-0012.
- 2026-12-07: from ISSUE-0010 and ISSUE-0027 (closed), recorded here: the plaintext policy (TLS or
  `LABPLAIN` off loopback) lives in the programs' shared `src/app/mcp_secopt`. Whether mcp.library
  should enforce it is to be judged with the ABI. No decision is taken.

- 2026-12-08: joint investigation recorded. Proposal and implementation sequence await review.
- 2026-12-08: maintainer approved the direction and sequence, and requested a review after B before C.

## Stage B candidate

Stage A adds a cleanup state that retains the run and prevents reuse or disposal until
native cleanup completes. Stage B adds experimental single-peer HTTP async vectors
54–59 to `mcp.library 0.7`. A consumer supplies an owner-task wake bit and drains
results while the library owns progress and worker lifetime. The native composition
fixture passed on project hosted x86_64 and emulated m68k. The [review evidence and
artifact IDs](../research/2026-12-08-http-async-a-b.md) record the measurements and
remaining qualification gaps. The [integration reference](../../docs/experimental-async-client.md)
documents the provisional API and the single-CPU limitation. The two independent
corrections are reported in ISSUE-0032 and ISSUE-0033. Stage C follows the acceptance recorded below.

## Acceptance and sequencing (2026-12-08)

The maintainer accepted stages A and B at `108b600` within the demonstrated
scope and authorized C. D awaits review of C. SMP, native async TLS, whole-path
stack high-water and independent SDK qualification remain open. The unchanged
m68k call memory plateau check also failed with the same samples in the unmodified
baseline. The D4 review belongs in aros-agents.
[Scope and original artifacts](../research/2026-12-08-http-async-a-b.md)

## Stage C acceptance

The optional [managed client](../../docs/experimental-managed-client.md)
incorporates the reusable hub's scheduler, catalogs and reconnection policy
with a native coordinator and shared execution pool. The [review evidence](../research/2026-12-08-managed-client-c.md)
covers native hosted and m68k runs, host and OpenCode regressions, stack and
memory measurements, and binary compatibility with the accepted B pin.
SMP, managed TLS, independent SDK and whole-path worst-case stack qualification
remain open. The maintainer accepted C at `931204e` within the demonstrated
scope. Stage D is authorized under ISSUE-0019. Stage E remains gated on that
review and the consolidated qualification assessment. Its deliverables include
the public ABI, headers, vectors, SDK and AROS-style library AutoDocs.


After the D acceptance review, evaluate OpenCode and agents.library/aros-agents
D4 in parallel using the same pinned experimental build and the B baseline
where applicable. Feed both consumer reports and the D ledger into the
consolidated review. Agree and validate pre-ABI changes against affected
consumers and transports before publishing the SDK and AutoDocs in E.
[Post-D sequence](../../docs/client-execution-and-transports.md#sequence-after-stage-d)


## Temporary consumer-first review

At the maintainer's direction, assess aros-agents D4 and OpenCode on the
`b8e30b7` checkpoint before further D expansion. Initial D4 can use the
accepted experimental HTTP composition contract. The composed same-agent
adapter remains to be proven in aros-agents. Keep the public ABI experimental
and complete the transport and consolidated reviews before E.
[Consumer review and proposed interventions](../../docs/consumer-integration-review.md)


The maintainer approved D4 as the current priority, followed by
aros-inference E5. MCP changes in this window require a reproduced D4
blocker. OpenCode review resumes later. The D transport and E ABI gates
remain intact.


The maintainer accepted aros-agents D4 at `4e9bdb9` within the hosted
loopback scope without new functional MCP changes. aros-inference E5 is
now the priority. D expansion, OpenCode follow-up and ABI stabilization
remain suspended. Preserve outstanding qualification and lifecycle limits.
