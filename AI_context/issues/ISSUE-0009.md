---
id: ISSUE-0009
title: "CAMD proof of concept"
status: done
priority: low
type: feature
owner: jaime
milestone: none
created_at: 2026-11-30
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0003]
---

# Why

A provider outside the library tests the tool interface before the ABI freezes.
It gates no milestone of either project (ADR 010).

# What

A separate optional program that lists CAMD endpoints through the public
`camd.library` API and exposes them as a read-only tool. It needs CAMD, not
MidiHub. Where it lives (own repository or an examples directory) is open.
**Out:** MidiHub code or headers here, MCP code or headers in MidiHub, real-time paths.

# Validation steps

- [x] no MidiHub reference in this repository's sources or build
- [ ] no mcp.library reference in MidiHub's sources or build
- [x] mcp.library tests pass without the adapter and without MidiHub installed
- [ ] MidiHub runs without mcp.library installed
- [x] adapter starts and fails cleanly when either library is missing

# Success / failure criterion

- Success: all steps hold and the tool needs no core change, or the needed
  change is recorded as a generic one.
- Failure: either project needs the other to build, run, test or close a gate.

# Log

- 2026-11-30: created as an early MidiHub tool after M1.
- 2026-11-30: rewritten; maintainer ruled out dependency in both directions (ADR 010).
- 2026-11-30: text search found no reference from `src`, `tests` or `Makefile`
  here to MIDI, nor to MCP as a word or prefix in the tracked text files of
  aros-midihub `85553db9d5`.
- 2026-11-30: adapter in adapters/camd; hosted run: 106, 107, 106 clusters as a link came and went. First version overflowed the answer limit, so it pages. MidiHub was not run.
- 2026-11-30: moved to tests/poc/camd as a proof of concept without precedent (proposed
  ADR 011). It did not validate provider independence: internal headers, same
  process, synchronous.
- 2026-12-05: the maintainer moved the demonstrator to ARDA (ISSUE-0018). CAMD stays only as the
  regression mcp.library needs: `camdprov` in the trial of ADR 011 (`trial.py`, drivers removed on
  m68k). No further MIDI-specific tests; the m68k crash of `camd.library` with the network MIDI
  drivers (2026-11-30) is not pursued here.
- 2026-12-07: **closed as superseded, with the maintainer's approval.**
  - ARDA is the demonstrator ([ISSUE-0018](ISSUE-0018.md), done), and the ADR 011 trial is the
    regression (`camdprov`, C, D, A `--lib` 28 of 28, hosted and m68k).
  - **Not verified here, and not blocking:** the two MidiHub-side steps (no mcp.library reference
    in MidiHub; MidiHub runs without mcp.library) belong to aros-midihub.
  - The log already records that the proof of concept did not validate provider independence.
