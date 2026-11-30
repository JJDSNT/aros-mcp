---
id: ISSUE-0015
title: "Architectural exercises for the provider contracts"
status: done
priority: high
type: research
owner: jaime
milestone: none
created_at: 2026-11-30
updated_at: 2026-11-30
blockers: []
depends_on: []
---

# Why

The library must not be frozen in a shape that limits its use as interoperability
infrastructure for all of AROS. Proposed ADR 011 names the concepts; these
exercises test whether the contracts can express real cases.

# What

Paper exercises: for each, write the participants, tools and resources,
identifiers, message sequence, ownership and failure cases, for models A, C and D.
Then list what the API must offer. **Out:** implementing providers or a framework.

## E1. Several components in one domain (MIDI)

CAMD, MIDI-CI, network MIDI and an application such as MidiHub offer complementary
capabilities, any of them absent. Where does each provider live, who owns names,
what identifies the same cluster or device across them?

## E2. ARexx application that quits in the middle of a call

Explicit descriptors over an existing ARexx port. The application quits, hangs or
fails while a call runs, and its port may vanish or be reused. Then the reverse: an
ARexx script calls MCP tools.

## E3. Volumes as a changing resource

Volumes appear and disappear. Read, observe changes with and without SSE, stale
references, paging. Tool or resource?

## E4. Musical composition and performance by an agent

An agent composes a piece, adjusts it to the instruments present and has it
performed, with **independent** providers of CAMD, MIDI-CI, NetMIDI and sequencing,
none knowing the others. It connects with the musical references in
`docs/research.md`. To be answered:

- **Aggregation versus composition.** What an endpoint does mechanically, and what
  only the agent knows (musical intent, choice of instruments, order of steps).
- **Time.** MCP never carries notes in real time. The sequencer owns the clock and
  schedules; the agent submits material and intent ahead. What is the unit: a
  score, a section, a pattern? Who owns tempo and transport, and how do several
  destinations, some over the network, stay in time?
- **Bulk data.** A score as argument, resource or file reference; the 16 KB body
  is a known limit (item 10 of provider-model.md).
- **Identity.** A NetMIDI session shows up as a CAMD cluster with a MIDI-CI device
  behind it. How does the agent know it is one instrument?
- **Discovery.** Capabilities from MIDI-CI change while the piece is prepared; a
  device disappears during performance.
- **Long operations.** Performing takes minutes. Handle returned at once, progress,
  stop; cancelling a request does not undo notes already sounding (all notes off).
- **Partial failure.** One of four providers fails after others took effect. What is
  reported, and who compensates?
- **Consent.** Listing, sending to an instrument, and changing a device's
  configuration by MIDI-CI need different authorization.
- **Iteration.** The agent listens or reads back and revises: what can be read back?

# Validation steps

- [x] E1 written for A, C and D
- [x] E2 written for A, C and D, with the ownership trace of the interrupted call
- [x] E3 written, with and without SSE
- [x] E4 written, with a timeline that separates agent, endpoint, provider and
      real-time work
- [x] API requirements extracted and compared with the limits in provider-model.md
- [x] review by the maintainer (first version; refinements of R4, R7, R10, R11, R15, R17, E2 and E4 made)

# Success / failure criterion

- Success: each exercise is expressed with the same generic contracts, or the
  missing contract is named; ADR 011 can be adopted, changed or rejected on it.
- Failure: an exercise needs a special case for its domain inside the library, or
  real-time work inside MCP.

# Log

- 2026-11-30: created at the maintainer's request.
- 2026-11-30: first version in [docs/provider-exercises.md](../../docs/provider-exercises.md), 16
  requirements. E2 has the ownership trace of the interrupted call but no separate
  treatment of A and D, so its step stays open. Waits for review.
- 2026-11-30: second version: E2 for A, C and D; R17; R4, R7, R10, R11, R15 deepened; E4 on
  cooperation by native APIs. Corrects an error of the first: a change signal does not
  make a positive `ttlMs` safe. Final text of ADR 011 in docs/adr-011.md awaits adoption.
- 2026-11-30: ADR 011 adopted by the maintainer. The contract is worked on in ISSUE-0017; E1 and E4
  still want review by the owners of CAMD, MIDI-CI and NetMIDI.
