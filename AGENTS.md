# Development guidance
Write documentation and commits in English. Treat research as evidence, not implementation mandates. Inspect upstream AROS and existing interfaces before proposing changes. Preserve native ownership of subsystems; do not duplicate CAMD, DNS-SD or TCP/IP. Record alternatives, licensing, dependencies, lifecycle contracts, tests and unresolved questions. Do not claim conformance or performance without reproducible results. Keep public ABI provisional until validated. Avoid mandatory external runtimes and unbounded allocations. Coordinate cross-project changes. Never expose arbitrary shell or ARexx execution by default.

Read docs/decisions.md and docs/roadmap.md first. Adopted ADRs supersede older exploratory wording. Begin with M0/M1 internal code and reproducible tests, not a broad documentation rewrite. Keep ABI provisional; record ownership evidence, abnormal-task limitations and normative protocol requirements. Group related changes into descriptive commits. Do not silently weaken schema validation or claim conformance from partial method coverage.

Start at AI_context/current_state.md and keep it and the issues current.

## Endianness independence (required)

Follow the [shared endianness policy](https://github.com/JJDSNT/aros-sdk/blob/main/POLICY.md#7-endianness-independence). Design portable code for both little-endian and big-endian targets; never implicitly depend on host byte order. Use explicit format/protocol conversions at binary boundaries, preserving existing native ABI semantics. Do not infer big-endian runtime qualification from cross-compilation or host tests.

Use the existing audit/portability workstream; do not create a duplicate audit. Keep unqualified targets explicitly pending.

Audit focus: reuse M4 in docs/roadmap.md and docs/portability.md; audit transport framing, binary extensions, socket/TLS dependencies and application/native ABI boundaries. Record exact revisions, configurations, findings, corrective actions, byte-vector/interoperability tests and actual LE/BE qualification or blockers. Preserve approved priorities and Express scope.

## AROS toolchains, SDKs and shared workspaces

AROS toolchains, SDKs and working rules live in `~/aros-sdk` (own git repository, https://github.com/JJDSNT/aros-sdk). Follow `~/aros-sdk/POLICY.md` and `~/aros-sdk/WORKFLOW.md`; read and update `~/aros-sdk/WORKSPACES.md` before creating, switching, building in, testing with or deleting any AROS worktree, build, image or shared host resource. Work only in directories your agent owns.
