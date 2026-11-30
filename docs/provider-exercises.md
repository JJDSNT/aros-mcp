# Provider exercises (ISSUE-0015)

Paper exercises behind ADR 011, second version after the maintainer's review of
2026-11-30. They ask what the contracts must express;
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
| e. application gone without replying | nobody | TERMINAL DONE with a tool error, "unknown whether it took effect"; message stays quarantined |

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
   timeout ends those calls, and the same holds for a provider that hangs: PROVIDER_GONE
   must not be promised for it.
5. Effects cannot be taken back. After b, c and e the answer is "unknown whether it
   happened". The contract should let a result say so instead of "failed".
6. No arbitrary command reaches the port: descriptor only, arguments validated, then
   quoted by the bridge. Quoting rules differ per application and are part of the
   descriptor.

### The three models

The trace above is the bridge's, wherever it runs. What differs is who is left
holding the stuck message, and what else it takes down.

| | A: bridge is a server of its own | C: bridge is a provider in its own task | D: bridge is a module in the endpoint |
|---|---|---|---|
| Runs the call | its own worker | its own task, after the endpoint handed the call over | a worker of the endpoint |
| While the application hangs | that server's workers fill; others unaffected | its session's slots fill; the endpoint's workers stay free | a worker of the **endpoint** per call, unless the call is deferred |
| b, c: client gone or timeout | server ends the call, keeps the message | endpoint ends the call at once; the provider is told and keeps the message | endpoint ends the call; module keeps the message |
| e: application gone, proven by task id | the bridge answers a tool error; nothing in MCP is gone | provider reports it as a failed call; its session is alive, so **not** PROVIDER_GONE | same, reported by the module |
| The bridge itself ends with calls in flight | its connections drop; client sees a transport failure | **PROVIDER_GONE** from the endpoint, on the end-of-task notice or the search by id | cannot end alone: unload is refused while a message is out |
| The bridge crashes, suspended | server mute, client times out | session looks alive; calls time out; health budget refuses it | a worker lost for good (ADR 006); endpoint goes on with fewer, or none |
| Memory never returned | in that program, until it ends and beyond | in the provider's program, same | in the endpoint, until restart |
| Unload or stop | refuse while messages are out, or leak and say so | same | same, and it blocks the endpoint's own stop |
| Code and reply port that the late reply needs | must stay loaded: program cannot leave | same | module cannot be unloaded |

Two kinds of disappearance must not be mixed: the **application behind** a provider
(an ordinary failed or unknown result, the provider's to report) and the **provider
session** itself (PROVIDER_GONE, the endpoint's to report). In A only the first exists
in MCP terms.

The last row is the strictest: a reply port lives in the bridge's memory, so a message
out with an application that may still answer **pins the bridge**, in all three. Only
proof that the application's task ended, and that the message was not passed on, would
release it, and ARexx cannot give the second. So the leak is bounded and declared, not
solved.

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
4. **Corrected.** The first version said the signal lets `ttlMs` be above zero safely
   without SSE. It does not: a client may treat what it holds as fresh for the whole
   `ttlMs`, and nothing that happens inside reaches it unless a notification is
   delivered. The signal invalidates what the **endpoint** holds; see R7.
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
   three providers; step 6 weighs a loss). Providers do not call each other **through
   MCP or the endpoint**. That is a rule about MCP, not about the subsystems: they go
   on cooperating by the native APIs they have. NetMIDI reaches CAMD as a driver, the
   MIDI-CI coordinator opens CAMD sessions, a sequencer sends through CAMD links and
   may follow a `realtime.library` conductor (present upstream, not studied here). Two
   providers may be two faces of cooperating, even of the same, subsystems.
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
7. **Consent.** Here reading, sounding an instrument, and writing a device's
   properties by MIDI-CI (may overwrite the user's sounds) differ. They are **examples**
   from one domain, not classes of the library; see R11.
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
| R4 | own, bound, recover and contain what a faulty provider consumes | E2 | no |
| R5 | express "unknown whether it took effect" | E2 E4 | no |
| R6 | carry tools **and** resources | E3 | no (5) |
| R7 | accept change signals that never block and coalesce, and keep endpoint invalidation apart from what a client holds | E3 E4 | no (7) |
| R8 | page lists and bound answers with a clear excess error | E1 | answer bound only (6) |
| R9 | arbitrate names, with a visible rule | E1 | no (9) |
| R10 | let results carry references with declared type, scope, stability and life | E1 E3 E4 | as plain JSON only |
| R11 | give a generic effect policy the caller, the provider and declared effects | E4 | exposure per tool only (4) |
| R12 | pass bulk by reference | E4 | no (10) |
| R13 | allow several endpoints and loops per program | A, library | no (1) |
| R14 | offer an asynchronous client with cancel by handle | E2 reverse | blocking only |
| R15 | state schema limits openly, so that none silently weakens conformance | all | closed, refused at registration (8) |
| R16 | keep domains, composition and transactions **out** | E4 | yes |
| R17 | negotiate capabilities and let providers and endpoints evolve apart | all | no |

### R4. Faulty providers

**Ownership.** Every item of a call has one owner at each moment, and the hand-over is
an event: request buffer (endpoint), arguments given to the provider (endpoint, lent
until quiescence), answer (provider until it is given, endpoint after), anything the
provider sent on (provider for ever). The endpoint never frees what is lent; it
**detaches**: the call ends for the client, and the lent item goes to quarantine.

**Budgets, per provider session:** calls running, calls queued, bytes lent, bytes of
answer, items in quarantine, change signals pending. A budget is fixed when the session
opens; exceeding one refuses that provider's calls, visibly, and nobody else's. Workers
are shared under a rule that one provider cannot hold them all; with two workers as
today that means deferred calls or at most one synchronous provider at a time.

**Health.** ACTIVE, then REFUSING when a budget is full or timeouts repeat, then back
to ACTIVE only when quarantined items really return. There is no automatic reset that
forgets them. A new session of the same provider starts clean but the old session's
quarantine stays counted at the endpoint, or a crashing provider could drain it by
reconnecting.

**Recovery.** Items return on a late answer, accepted and dropped; or when the
provider's task is proven ended (hook or id) **and** the lent memory was only lent to
that task. Otherwise they stay until the endpoint ends, as declared loss.

**Containment is accounting.** AROS shares memory: a provider can still corrupt, loop
at high priority or exhaust memory on its own. Nothing here isolates (ADR 008).

### R7. Two different things called stale

| | Endpoint's own copies | What the client holds |
|---|---|---|
| Examples | merged `tools/list`, a cached resource | a listing it received |
| Invalidated by | the provider's signal, at once | `ttlMs` running out, or a delivered notification |
| Who decides | endpoint | client; the server only hints |
| Without SSE | works | cannot be reached |

Rules: the signal only marks the endpoint's copy. `ttlMs` is a promise about the
client and stays 0 unless the provider can state for how long the answer will hold, or
a notification path exists and is declared. A client may act on an old listing, so a
call on something that is gone must fail clearly (R10), whatever the caches say.
A lost signal must leave the copy marked: losing detail is allowed, losing the fact is
not.

### R10. References

| Attribute | Values | Meaning |
|---|---|---|
| type | domain's name, as `midi.endpoint` | defined by the domain, opaque to the library |
| scope | provider session, endpoint, machine, domain-global | where it is unique |
| stability | transient, until restart, persistent | whether it survives |
| life | until event, until time, unbounded | when it ends, and the error after |
| authority | who resolves it | a provider, or a domain agreement |

Examples: a performance id is session, transient, until event. A CAMD stable endpoint
id would be machine, persistent. A MUID is transient and must never be persisted. A
volume reference is machine, until removal, and may return.

**Between machines** nothing may be assumed unique. One agent may talk to two AROS
machines, both with `test.in.0`, and a NetMIDI session is seen from both ends under two
names. So a reference is meaningful only together with the endpoint it came from, and
that the two ends are one session is domain knowledge (an id the network protocol
itself carries), joined by the agent.

There is no good machine identity to lean on: `serverInfo` is reported by the sender and
not verified, the DNS-SD instance name may be renamed on conflict, as we saw ("(2)"),
and addresses change. **Open**: what names an endpoint durably; TLS identity is a
candidate (ISSUE-0013). Until then scope is at most "machine", through the endpoint it
was obtained from. A reference is a name, never an authorization.

### R11. Effects, generically

The library carries **declared effects**, not levels. Attributes that any domain can use:

| Attribute | Question it answers |
|---|---|
| observes | does it only read, and is what it reads sensitive |
| changes | what kind of state: transient, persistent, outside the machine |
| reversible | can the effect be undone, by what |
| repeatable | is calling twice the same as once |
| perceptible | can a person notice it at once (sound, screen, motion) |
| reaches | this machine, a peripheral, the network |

A policy, owned by the endpoint, maps caller, provider, tool and effects to allow, ask
or deny. The three musical cases become rows of one policy. Others: formatting a disk
(persistent, not reversible), moving a window (perceptible, reversible). Declarations
come from the provider and are **claims**: policy may be stricter than the claim, never
looser because of it; unknown or missing means ask or deny. MCP tool annotations
(`readOnlyHint` and the like) are derived from them and are hints to the client.

### R15. Schemas without silent loss

The specification requires support of JSON Schema 2020-12 and validation by the declared
dialect. Our validator is a closed subset. Being closed is safe against silent
acceptance, but conformance is lost if it is hidden. So:

1. A schema outside the subset is refused at registration, with the keyword named, and
   the refusal is visible to whoever runs the endpoint. Never stripped or ignored.
2. A provider may take validation upon itself for a tool: the full schema is published
   as it is, the endpoint says it did not validate, and the provider must. That is a
   declared mode, not a fallback.
3. What is published is byte for byte the provider's schema.
4. The subset is versioned (R17), and the documentation says: no claim of full
   2020-12 support while it is a subset.
5. `x-mcp-header` is refused by the server today; on the client it is honoured. A
   provider that needs it must see that refusal, not find its header missing.
6. Output: `outputSchema` obliges the server to conform; without a check the endpoint
   must not publish one it did not validate, unless in the mode of rule 2.
7. External `$ref` is never fetched.

Open: whether rule 2 satisfies "servers MUST validate" when the provider is the part
that does; we read it as yes, the server being both, but it is a reading.

### R17. Negotiation and independent evolution

Three versions move apart and must not be tied: the **MCP protocol** (client and
endpoint), the **provider interface** (provider and endpoint), and the **capabilities**
of one provider (its tools and resources).

1. A provider session opens with the range of interface versions it speaks and the
   features it can use (deferred answers, resources, signals, bulk references, own
   validation). The endpoint answers with one version and the features granted. No
   overlap: refused, with both ranges reported.
2. Structures carry their size and version; unknown tags, fields and features are
   ignored by default, and "must understand" is explicit. This is the practice of
   dnssd.library events and of TagItem interfaces.
3. Nothing is inferred from a library version number.
4. An old provider works with a new endpoint and the reverse, with less: without
   deferred answers it gets fewer calls at once, without signals its listings are never
   kept. The degraded form is stated, not guessed.
5. MCP revisions are the endpoint's matter. A provider never sees them; what it cannot
   express in an older revision is withheld from that client, visibly in the listing.
6. Features map to what the endpoint advertises in MCP, and it advertises only what it
   can do for **all** it lists: `listChanged` needs signals from every provider listed,
   or its own polling.
7. A provider may change its tools during a session. A call names the listing it was
   made from only if the provider asks for it; otherwise arguments are checked against
   the current schema and a mismatch is an error, not a guess.
8. Handles and references do not cross a provider's restart unless declared persistent.
9. Removing a feature needs a period in which both exist.

Today there is nothing of this, and there is no ABI to protect yet, which is why it can
still be put in.

R1 to R5 and R7 touch the state machine of M0b; the others do not, as far as seen.

## What the models need

| | A | C | D |
|---|---|---|---|
| R1 to R4 | only inside one program | yes, the core of it | R1 for unload; R2 so that a slow call frees a worker; R4 hardest, the endpoint shares the fate |
| R9 | host | yes | yes |
| R13 | yes, or one program per provider | once | once |

All three use R2, R5 to R8, R10 to R12, R15 and R17 alike. So one provider interface can
serve the three **if** it is asynchronous and carries a provider session; a synchronous
interface fits A and D only. This supports, and does not prove, keeping them open.

## Not answered here

- Where descriptors of installed, not running, providers live (ISSUE-0016).
- Whether an MCP mechanism for long work (the tasks extension) suits R4 and E4; the
  official suite has scenarios for it, not read.
- Authentication of callers, needed by R11.
- Cost of any of this on a small machine.
- E1 and E4 were not reviewed by the owners of those subsystems.
