# Current state — aros-mcp

Updated: 2026-11-30

## Summary

M0a (protocol core, host only) is implemented on branch `m0a-protocol-core` and
in review. Nothing has run on AROS yet. No MCP conformance is claimed.

## Issues

| ID | Title | Milestone | Status | Priority |
|---|---|---|---|---|
| [0001](issues/ISSUE-0001.md) | Portable protocol core | M0a | review | critical |
| [0002](issues/ISSUE-0002.md) | Request ownership state machine | M0b | ready | critical |
| [0003](issues/ISSUE-0003.md) | Read-only server on hosted AROS | M1 | backlog | critical |
| [0004](issues/ISSUE-0004.md) | Official conformance tool and Inspector | M0a | blocked | high |
| [0005](issues/ISSUE-0005.md) | `subscriptions/listen` versus ADR 004 | M1 | ready | high |
| [0006](issues/ISSUE-0006.md) | Choose a project license | none | blocked | high |
| [0007](issues/ISSUE-0007.md) | Compare with cMCP modules | M0 | backlog | medium |
| [0008](issues/ISSUE-0008.md) | m68k run-time cost | M1 | backlog | medium |
| [0009](issues/ISSUE-0009.md) | Early read-only MidiHub tool | M1 | backlog | medium |
| [0010](issues/ISSUE-0010.md) | Tool security MUSTs | M1 | backlog | high |

## Decisions waiting for the maintainer

1. License (ISSUE-0006).
2. Permission to install and run the official npm tools (ISSUE-0004).
3. Accept or reject moving a MidiHub tool from M5 to right after M1 (ISSUE-0009).

## Pinned revisions

- MCP specification repository: `1f91d4918d3ac1bcba1ecfa06832c2ef1429994c`, `2026-07-28`
- AROS `upstream/master` read for the desk audit: `83004d5cc9f5b3703d531c26f421d45d7a35f9fb`
- JSONTestSuite: `1ef36fa01286573e846ac449e8683f8833c5b26a`
- cMCP HEAD seen, not audited: `4e32a11e3eadf988956cc8a14f9c37e101dc5efa`

## Findings

- [M0a evidence](research/2026-11-30-m0a-evidence.md): commands, results, limits.
- [Upstream desk audit](research/2026-11-30-upstream-desk-audit.md): regex, mbedTLS,
  `NP_ExitCode` and dnssd exist in upstream; read, not run.

## Next

1. ISSUE-0002, on the host with threads and allocation failure.
2. ISSUE-0003, plain executable first, no shared library.
