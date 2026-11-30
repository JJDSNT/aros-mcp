# AI_context — aros-mcp

Operational memory: what is in progress, **why**, and **what evidence** closes it.

- `README.md` and `docs/` at the repository root state scope, ADRs and gates.
- `AI_context/` tracks work, findings, and what was validated or refuted.

Start every session at [`current_state.md`](current_state.md).

## Flow

```text
Question or gap
 -> issue (why, what, success criterion written BEFORE results)
 -> work or spike, evidence in research/ with pinned revisions
 -> review: met, blocked or refuted?
 -> consolidated/ + update docs/ and current_state.md
```

A refuted hypothesis is a result: consolidate it with the reason.

## Structure

- `current_state.md`: short snapshot, pinned revisions, next steps.
- `issues/`: active work. `consolidated/history/`: closed issues.
- `research/`: dated evidence notes.
- `consolidated/`: stable knowledge.
- `templates/`: issue and consolidated models.

Statuses: `backlog`, `ready`, `doing`, `review`, `done`, `consolidated`, `blocked`.
Priorities: `low`, `medium`, `high`, `critical`.
Types: `feature`, `bug`, `research`, `spike`, `test`, `infra`, `docs`, `upstream`, `external`.
Milestones: M0a, M0b, M1 to M5 (`docs/roadmap.md`), or `none`.

## Quick view

```bash
for f in AI_context/issues/ISSUE-*.md; do
  head -14 "$f" | grep -E "^(id|title|status|priority|milestone|blockers):"; echo
done
```

Issues are numbered sequentially and numbers are never reused.

## Rules for agents

- Development happens on `main`, without pull requests, while there is no stable
  version in production (maintainer, 2026-11-30).
- Never state that something works on AROS without running it there. Host
  results are host results; a cross-compile is only a cross-compile.
- Cite revision and path for every claim about upstream code or the spec.
- No conformance claim while a normative MUST is open (see the issues).
- A test that passes proves little until something shows it can fail: extend
  `tests/host/mutants.py` with new checks.
- mcp.library and MidiHub never depend on each other, in code, build, tests or
  gates (ADR 010). Integration is separate and optional; its form is
  open (proposed ADR 011) and `tests/poc/camd` is no precedent.
- mdnsd/dnssd and CAMD are owned elsewhere; record requirements, do not implement.
- Changes intended for AROS upstream carry no AI attribution lines.
