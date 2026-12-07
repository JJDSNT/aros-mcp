---
id: ISSUE-0030
title: "mcp.library: evolution and stabilization of the public ABI"
status: backlog
priority: medium
type: design
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0012]
---

# Why

ISSUE-0012 closed with the library as an internal, unstable interface: L1 to L6 done, and no
public header or version promise. L6 and the later work left questions that a public ABI must
answer. This issue gathers them. **It takes no architectural decision in advance**: each point is
to be judged from real consumers, as the maintainer's guideline 6 of ISSUE-0012 asks.

# Points to settle (none decided)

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

No implementation and no ABI freeze until the maintainer opens this front.

# Log

- 2026-12-07: created at the maintainer's request, at the close of ISSUE-0012.
- 2026-12-07: from ISSUE-0010 and ISSUE-0027 (closed), recorded here: the plaintext policy (TLS or
  `LABPLAIN` off loopback) lives in the programs' shared `src/app/mcp_secopt`. Whether mcp.library
  should enforce it is to be judged with the ABI. No decision is taken.
