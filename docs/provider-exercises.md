# Provider exercises (ISSUE-0015)

Paper exercises for proposed ADR 011. They ask what the contracts must express;
they choose no model. A, C and D are those of [provider-model.md](provider-model.md):
A one server per provider, C endpoint with providers in other tasks, D endpoint
that loads modules. "Must" below means "or the exercise fails". Facts are cited;
everything else is design on paper and has not been run.

## Vocabulary used

- **Call**: one MCP request dispatched to one provider.
- **Provider session**: from a provider's arrival at an endpoint to its departure.
- **Outcome**: what the caller gets, once. Today DONE, CANCELLED, TIMEOUT, SHUTDOWN.
- **Reference**: a name a provider gives to something in its domain.

## E1. Several components in one domain (MIDI)

Evidence: CAMD lists clusters by name; 106 of them on the hosted image with no
program linked (`tests/poc/camd`). The MidiHub project's `MIDI_CI_ARCHITECTURE.md`
(`85553db9d5`, read; it is design plus a prototype) selects a resident coordinator
as sole owner of MIDI-CI state, `midici.library` as the public boundary that
marshals to it, and the CAMD **stable endpoint id** as the key of its records; a
MUID is never persisted or derived from it. MidiHub configures it and is not needed.

| Provider | Owns the semantics of | Offers | Absent when |
|---|---|---|---|
| CAMD | endpoints, clusters, links | list, state | no camd.library |
| MIDI-CI | device capabilities, profiles, properties | discover, read, set | no coordinator |
| NetMIDI | network sessions, peers | list, invite, state | netmidid not running |
| MidiHub | routes, aliases, desired policy | routes, apply | not installed |

Findings:

1. A library is not a provider here. `midici.library` is a boundary; the owner is
   the coordinator. In D the module would call the library, like any client, and
   must not own MIDI-CI state. In C the coordinator itself could be the provider.
   In A it would also be a server. **The contract must not care which.**
2. Absence is normal. Each provider arrives and leaves alone. Two of them asking each
   other is not needed for any listing.
3. Identity is by domain agreement, not by MCP: the stable endpoint id. A name such
   as `test.in.0` is a label, and may change or repeat. The contract must let a result
   carry a typed reference, and the domain, not the library, defines the type.
4. Names: `midi.endpoints.list`, `midi.ci.properties.read`. The dot is legal in tool
   names. Who grants `midi.`? If nobody, two providers collide; if the endpoint,
   there must be a rule for the loser (refuse, or rename visibly).
5. The set is large: 106 clusters did not fit one answer. Paging belongs to the
   provider; the contract only bounds an answer and reports the excess clearly.

| | A | C | D |
|---|---|---|---|
| Arrival and departure | server starts and stops | session opens and closes | module loads; unload needs no call inside |
| A provider crashes | its server is gone | its calls end PROVIDER_GONE | the endpoint is hit too |
| Names | host disambiguates servers | endpoint must arbitrate | endpoint must arbitrate |
| Cost for 4 providers today | about 4 x 320 KB | one set of buffers plus queues | one set of buffers |

## E2. ARexx application that quits in the middle of a call

A bridge turns an explicit descriptor into tools; each call is one RexxMsg to the
application's public port. ARexx commands are strings without types, and a reply is
a message returned with result codes.

Ownership trace, call in flight, application quits:

| Step | Owner of RexxMsg | Call state |
|---|---|---|
| bridge allocates it, its own reply port inside | bridge | RUNNING |
| find port and put, in one Forbid() | application | RUNNING |
| a. replied | bridge | TERMINAL DONE, then freed |
| b. client disconnects | application still | TERMINAL CANCELLED; **message cannot be freed** |
| c. timeout | application still | TERMINAL TIMEOUT; message cannot be freed |
| d. port removed properly, message replied with failure | bridge | TERMINAL DONE with tool error |
| e. application gone without replying | nobody | TERMINAL PROVIDER_GONE; message leaks or stays quarantined |

Findings:

1. The outcome and the memory end at different moments. `mcp_pool` already says so
   (terminal is not quiescent). What is missing is that quiescence may **never** come
   (e). The contract needs a quarantine with a bound: so many stuck calls per
   provider, then the provider is refused, and the count is visible.
2. Today one such call occupies a worker until it returns; two block the server. So
   the handler must be able to return "later" and free the worker: deferred answer.
3. Recognising e: `dnssd_server.c` uses the end-of-task hook of task.resource and, as
   recovery, `FindTaskByPID()` on the task id. A port name says nothing: another
   program may have taken it. Put the task id of the port's owner with the call.
4. A task that hangs, or crashed and was left suspended, still exists. Only the
   timeout ends those calls; PROVIDER_GONE must not be promised for them.
5. Effects cannot be taken back. After b, c and e the answer is "unknown whether it
   happened". The contract should let a result say so instead of "failed".
6. No arbitrary command reaches the port: descriptor only, arguments validated, then
   quoted by the bridge. Quoting rules differ per application and are part of the
   descriptor.

Reverse: an ARexx script calls MCP tools. A port (say `MCP`) takes typed requests and
replies when the call ends. The script waits in its own reply; interrupting it
cancels. Needs from the library: an asynchronous client call that completes by
message, cancel by handle, and results addressable from a language without JSON. It
must not let a remote answer become an ARexx command: results are data.

## E3. Volumes as a changing resource

Read now with the tool `list_volumes`. As a resource: `aros-volume:` URIs, one list.

| Question | Tool | Resource |
|---|---|---|
| Who decides to read | the model | the host or user |
| Change without SSE | call again | read again; `ttlMs` may say how long |
| Change with SSE | none | `resources/updated`, needs `subscriptions/listen` |
| Natural fit | actions, questions with arguments | state with an address |

Findings:

1. Both are needed: state as resource, actions as tools. The provider contract cannot
   be a list of functions only.
2. A volume name is a label: two disks may share it and a disk may return. The
   reference must carry more (volume creation date, as DOS itself does) and using a
   stale one must give a clear error, not another disk.
3. Change reaches the provider by its own means. The contract needs "this changed"
   from provider to endpoint, callable from the provider's task, never waiting for
   the endpoint and **coalescing**: many changes become one, or a full queue loses
   the detail but never the fact.
4. Without SSE the same signal still has use: it lets `ttlMs` be above zero safely.
   So the signal does not depend on ISSUE-0005; its delivery does.
5. `tools/list` changes too when providers come and go, so it is the same mechanism.
6. An open question of policy: volume names are private; `cacheScope` stays private.

## E4. Composition and performance by an agent

Independent providers: CAMD, MIDI-CI, NetMIDI, **sequencer**. None knows another.
The user says: "a slow piece for what I have connected; let me hear it; softer".

| t | Agent (meaning) | Endpoint (mechanics) | Providers (effects) | Real time |
|---|---|---|---|---|
| 0 | what is there? | dispatches 3 reads | CAMD, NetMIDI, MIDI-CI answer with references | - |
| 1 | joins them: same endpoint id, one instrument; picks parts | - | - | - |
| 2 | writes the score | passes bulk by reference | sequencer takes it, checks it, gives a score id | - |
| 3 | asks consent: "play on X, Y" | applies policy per tool | - | - |
| 4 | start(score id) | answers at once with a performance id | sequencer owns the clock | **sequencer plays; nothing passes MCP** |
| 5 | watches, or sleeps | reads state | state: bar 12, Y offline | continues or stops by the policy given at 4 |
| 6 | Y vanished: decide | signal of change | CAMD or NetMIDI report the departure | - |
| 7 | stop(performance id) | dispatch | sequencer: all notes off, per destination | - |
| 8 | "softer": edits the score, not the events | - | sequencer takes revision 2 | from a bar boundary |

Findings:

1. **Aggregation** is columns 3: naming, dispatch, policy, signals. **Composition** is
   column 2 and needs knowledge the endpoint must not have (step 1 joins references of
   three providers; step 6 weighs a loss). No provider calls another.
2. **Time.** The unit is a score or section submitted ahead. Tempo and transport have
   one owner, the sequencer. Several destinations stay together because one scheduler
   sends to all with their latencies; an agent cannot align two providers. A network
   destination's own timestamps are the transport's matter. If a design needs MCP
   between two notes, it is wrong.
3. **Bulk.** A score exceeds the 16 KB body sooner or later. Options: raise the bound
   (memory on small machines), upload in pieces with an id, or a reference to a file
   the provider may read under policy. The contract should carry an opaque reference
   and size; none is chosen.
4. **Long work.** Start returns at once with a handle; the request ends, so closing
   the connection does not stop the music. The spec's stateless model asks for such
   explicit handles. A handle belongs to its provider, is bounded in life, and dies
   with the provider session; a later use gives "no longer exists".
5. **Cancelling is not undoing.** Cancelling request 4 before its answer leaves
   "unknown whether it plays". The agent must be able to ask `performances.list`:
   every provider that starts things must be able to list them.
6. **Partial failure.** Playing to X and not Y is a legitimate result. The result
   carries per-destination status; compensation (stop X too?) is the agent's. The
   library offers no transaction.
7. **Consent.** Reading, sounding an instrument, and writing a device's properties by
   MIDI-CI (may overwrite the user's sounds) are three levels. So exposure per
   endpoint is not enough: policy needs the tool's **effect class**, declared by the
   provider and not trusted as protection, and the caller's identity.
8. **Safety.** The provider session ending must silence what it started. The duty is the
   sequencer's; its death is why the owner of an output must be able to silence it
   (a MIDI provider matter, not MCP's).
9. **Feedback.** What can be read back is the score, the state and, with another
   provider, recorded MIDI or audio. Listening is a separate capability.

It meets the references of `docs/research.md` (structured musical tools, sessions with
a person in the loop) without adding a domain to the library.

## Requirements found

"Today" refers to the limits listed in provider-model.md.

| # | The contract must | From | Today |
|---|---|---|---|
| R1 | let a provider arrive and leave while calls run | E1 E2 | no (2) |
| R2 | let a call be answered later, from another task | E2 E4 | no (3) |
| R3 | have the outcome PROVIDER_GONE, and say what it does not cover | E2 | no (3) |
| R4 | bound and show calls that never become quiescent | E2 | no |
| R5 | express "unknown whether it took effect" | E2 E4 | no |
| R6 | carry tools **and** resources | E3 | no (5) |
| R7 | accept change signals that never block and coalesce | E3 E4 | no (7) |
| R8 | page lists and bound answers with a clear excess error | E1 | answer bound only (6) |
| R9 | arbitrate names, with a visible rule | E1 | no (9) |
| R10 | let results carry references whose type the domain defines | E1 E3 E4 | as plain JSON only |
| R11 | give policy the caller, the provider and an effect class | E4 | exposure per tool only (4) |
| R12 | pass bulk by reference | E4 | no (10) |
| R13 | allow several endpoints and loops per program | A, library | no (1) |
| R14 | offer an asynchronous client with cancel by handle | E2 reverse | blocking only |
| R15 | say which schema subset providers may use | all | closed, undocumented as contract (8) |
| R16 | keep domains, composition and transactions **out** | E4 | yes |

R1 to R5 and R7 touch the state machine of M0b; the others do not.

## What the models need

| | A | C | D |
|---|---|---|---|
| R1 to R4 | only inside one program | yes, the core of it | R1 for unload; R2 so that a slow call frees a worker |
| R9 | host | yes | yes |
| R13 | yes, or one program per provider | once | once |

All three use R2, R5 to R8, R10 to R12 and R15 alike. So one provider interface can
serve the three **if** it is asynchronous and carries a provider session; a synchronous
interface fits A and D only. This supports, and does not prove, keeping them open.

## Not answered here

- Where descriptors of installed, not running, providers live (ISSUE-0016).
- Whether an MCP mechanism for long work (the tasks extension) suits R4 and E4; the
  official suite has scenarios for it, not read.
- Authentication of callers, needed by R11.
- Cost of any of this on a small machine.
- E1 and E4 were not reviewed by the owners of those subsystems.
