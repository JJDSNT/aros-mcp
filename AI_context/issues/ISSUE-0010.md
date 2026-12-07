---
id: ISSUE-0010
title: "Tool security MUSTs"
status: done
priority: high
type: feature
owner: jaime
milestone: M1
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

`server/tools.mdx` requires servers to implement access controls, rate limit calls and sanitize outputs. Only input validation exists.

# What

Per-tool exposure policy (default deny), a call rate bound, and a written rule for output text.

# Validation steps

- [x] denied tool is neither listed nor callable
- [x] rate bound test
- [x] plaintext HTTP stays on loopback: off loopback it needs TLS or `LABPLAIN` (2026-12-07)

# Success / failure criterion

- Success: each MUST has a test or a documented deviation.
- Failure: any non-loopback exposure before this closes.

# Log

- 2026-11-30: created.
- 2026-11-30: exposure default deny, rate bound with 429, output escaped and forced to UTF-8, Host and Origin checks. Authentication does not exist: LISTEN beyond loopback stays a bench feature.
- 2026-12-07: **kept open by the maintainer's decision** (the review of the six issues).
  - **Done since:** default-deny exposure, the rate bound (429), escaped UTF-8 output, and the
    Host and Origin checks. Then TLS (ISSUE-0013, T1 to T5), the Bearer token (ADR 015) refused
    over plaintext unless `PLAINAUTH`, and `test_*` tools only with `TEST`.
  - **The current limitation:** `mcpserver` with `LISTEN` still accepts plaintext HTTP off
    loopback. The benches use it (O4 direct on 192.168.166.2, lab entries). The step "plaintext
    HTTP stays on loopback" is therefore not met.
  - **The maintainer's preference, for later, not implemented now:** plaintext HTTP off loopback
    should need an explicit lab option, distinct from `LISTEN`.
- 2026-12-07: **implemented, awaiting the maintainer's approval** ([note](../research/2026-12-07-i0010-i0027.md)).
  - **The policy:** plaintext HTTP stays allowed on loopback. Off loopback a server needs TLS, or
    `LABPLAIN`, an explicit lab option distinct from `LISTEN`; without either it refuses to start.
  - **Authentication unchanged:** ADR 015, `PLAINAUTH`.
  - **Where:** one module shared by `mcpserver` and `ardamcp` (`src/app/mcp_secopt`, host 18 checks).
    The library is unchanged; moving the policy there is for ISSUE-0030.
  - **The benches:** 24 hosted scripts pass `LABPLAIN`; they were not run again.
  - **Hosted:** the policy's 7 checks passed in `oc0027.script`.
- 2026-12-07: **closed with the maintainer's approval.**
  - **The evidence, kept as recorded:** hosted `oc0027.script`, run 1, 16 passed and 1 failed
    ([note](../research/2026-12-07-i0010-i0027.md)). The failure was the checker's, not the
    product's: its pattern expected a dotted address, and `mcpdiscover` prints the announced host
    name (`https://arosbox.local:8443/mcp`). The pattern was corrected afterwards; the test was not
    repeated.
  - **The remaining limitation goes to its own front:** the policy lives in the programs
    (`src/app/mcp_secopt`), not in mcp.library. Whether the library should enforce it is
    [ISSUE-0030](ISSUE-0030.md)'s.
