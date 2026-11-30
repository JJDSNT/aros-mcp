# CAMD proof of concept

**Not an architectural precedent (ADR 011).** It includes internal headers, runs
in the same process and answers synchronously, so it shows that the core can be
used by another program. It says nothing about how independent components should
provide capabilities, nor where such code should live.

Standalone program: one read-only tool, `list_midi_clusters`, read through the
public `camd.library` API. It needs neither MidiHub nor any MidiHub header, and
nothing in mcp.library or MidiHub needs it (ADR 010). Loopback only. It only
reads cluster names and participant counts; no MIDI data passes through it.

Build: `tools/build-aros.sh OUTDIR`. Run: `mcpcamd [PORT]`, stop with Ctrl-C.
The list is paged (`offset`, `limit`): a system with MIDI drivers easily has more
than a hundred clusters, participants or not.
