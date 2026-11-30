# Development guidance
Write documentation and commits in English. Treat research as evidence, not implementation mandates. Inspect upstream AROS and existing interfaces before proposing changes. Preserve native ownership of subsystems; do not duplicate CAMD, DNS-SD or TCP/IP. Record alternatives, licensing, dependencies, lifecycle contracts, tests and unresolved questions. Do not claim conformance or performance without reproducible results. Keep public ABI provisional until validated. Avoid mandatory external runtimes and unbounded allocations. Coordinate cross-project changes. Never expose arbitrary shell or ARexx execution by default.

Read docs/decisions.md and docs/roadmap.md first. Adopted ADRs supersede older exploratory wording. Begin with M0/M1 internal code and reproducible tests, not a broad documentation rewrite. Keep ABI provisional; record ownership evidence, abnormal-task limitations and normative protocol requirements. Group related changes into descriptive commits. Do not silently weaken schema validation or claim conformance from partial method coverage.

Start at AI_context/current_state.md and keep it and the issues current.
