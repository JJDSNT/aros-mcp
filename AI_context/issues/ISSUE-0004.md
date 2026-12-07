---
id: ISSUE-0004
title: "Official conformance tool and Inspector"
status: done
priority: high
type: test
owner: jaime
milestone: M0a
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

Our own tests share our own reading of the specification.

# What

Run the official conformance tool and a pinned Inspector against `build/posix_server`. Seen on npm: conformance 0.1.16 (latest), 0.2.0-alpha.12; Inspector 2.17.0. Whether they cover 2026-07-28 was not checked.

# Validation steps

- [x] confirm 2026-07-28 coverage
- [x] record versions and every failing scenario
- [x] revisit HTTP status of application errors
- [x] both revisions' requirement sets, every failure classed (2026-12-07)
- [x] Inspector run (2.18.0 CLI, 2026-12-07)

# Success / failure criterion

- Success: every applicable scenario passes, or the failure has an issue.
- Failure: unexplained failure.

# Log

- 2026-11-30: created.
- 2026-11-30: conformance 0.2.0-alpha.12 run for server and client; the Inspector has not been run.
- 2026-12-07: **the requirement sets of both revisions, and the Inspector; awaiting the maintainer's
  approval** ([note](../research/2026-12-07-i0004-conformance.md)).
  - **Runs:** conformance 0.2.0-alpha.12 (still the newest), `--requirements 2026-07-28` and
    `2025-11-25`, server and client, on the host.
  - **Every failure classed:** a defect; optional and not announced; no fixture for a feature not
    offered; recorded in another issue (0005, 0011, 0022); or not scored.
  - **One defect, fixed:** in `auto` mode the client took any `server/discover` result for a modern
    server. It is now modern only when `supportedVersions` names 2026-07-28. Found by the legacy
    `initialize` scenario, which now passes 2 of 2.
    - test_client 628 checks, `make test-era` and `make test`: all pass;
    - AROS x86_64 and m68k built.
  - **The Inspector** 2.18.0 (CLI): legacy only, correct against the dual-era server; refused
    cleanly by a modern-only one.
  - **No conformance claim:** many primitives are not offered, OAuth among them (ADR 015).
- 2026-12-07: **closed with the maintainer's approval. No full conformance is claimed.**
  - **The raw results and the classification are kept:**
    [evidence archive](../research/evidence/2026-12-07-conformance-raw.tar.xz) and
    [note](../research/2026-12-07-i0004-conformance.md). The note's table links every scored
    scenario not passed, stateless and caching included, to its class and front.
  - **The fronts:** ISSUE-0005, 0011, 0022 and the new 0031 (OAuth, evaluation only).
  - **The era-probe fix:** validated by running it on the host, built for AROS x86_64 and m68k;
    not yet run on AROS.
