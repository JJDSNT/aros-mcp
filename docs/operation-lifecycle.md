# Principles of bounded cooperation

Learned while building the provider contract (ADR 011, ISSUE-0015 and 0017), and written
so as not to depend on MCP: they concern any two parties that share an address space, one
lending memory and time to the other. Each says what holds, why, and how far it goes.
None is an API; none decides between models A, C and D. Other projects with the same kind
of problem (an agent library, for one) may use them; nothing here depends on those, nor
they on this.

## Ownership and identity

1. **Lending is not giving.** The lender owns the memory through the whole loan; "late",
   "cancelled" and "timed out" change who waits, not who may still write. A slot is free
   when it has come back, and at no other event.
2. **Terminal is not quiescent.** Exactly one outcome is recorded, and it is recorded early.
   Reuse waits for the last reference, which is another event.
3. **An operation is named by place and turn.** (slot, serial), the serial growing with every
   taking and never repeated. Place alone lets a duplicate or late answer finish a
   stranger's call: this happened here, and a model found it. A generation names the
   session in the same way. Where a number could come round, its width is part of the
   proof: 64 bits here.
4. **Ownership is transitive.** A provider that passes something on (an ARexx message, an
   I/O request) holds its caller's slot until it has it back, and cannot end before. *An
   ARexx message cannot be withdrawn*: if the application never replies, the provider's
   port, code and process stay. Ending anyway turns a leak into corruption.

## Failure

5. **Four records, none settling another:** resources (come back on return), failures (of this
   session), quarantine (out with nobody waiting), and what the past owes (of the account).
   One success speaks for itself only; a late return gives memory back, not the record.
   Two versions of this contract broke that rule and passed their tests, until the tests
   asked about *other* operations.
6. **Quarantine lowers only by return, or by proof.** Declaring a provider ended is a claim
   that nothing of it remains, its hand-ons included. What never returns stays counted,
   because it is gone; forgiving it is an explicit act of the owner.
7. **Say what is known of the effect:** none, unknown, happened. "Not answered" is not "not
   done". Timeouts of an operation that only waited are reported as unknown too: the
   contract does not know, and the annotation is the provider's claim.
8. **Every recovery has a bound in both directions:** it cannot be forced by the party it
   holds back, and it is not closed for ever without a cause that still exists.

## Budgets and progress

9. **Limits add up along every axis by which one can multiply itself:** call, session,
   account, endpoint, across reconnection and renaming. A limit per session is none.
10. **Charge the account the lender chose, never the name claimed.** No registry is needed:
    all that cannot be recognised share one account.
11. **A reserve is a promise to a named account and nothing else is.** In a shared account, a
    well-behaved party is served *if it is in and has nothing out*. It is not promised room,
    nor when. Only an account of its own changes that. More cannot be promised without
    trusting an identity, and is not.
12. **Shared answers are budgets as well.** A list that fails when it is too long lets one party
    blind everybody to all. Page it, and refuse at the door what does not fit a page alone.
13. **Containment is accounting, not isolation.** It bounds what is consumed through the
    contract. In one address space, nothing here stops a write to the wrong place.

## Time

14. **Cancellation must be told, not only recorded.** A provider that waits for an event learns
    by a signal, coalesced, outside locks, that nobody waits any more, and gives the call
    back. Returning it remains its duty. The first contract had no such signal; the echo
    providers could not show that, a MIDI provider did at once.
15. **A turn is paid once.** A deferred operation queued for its dispatch does not queue again for
    its answer. Answers first cannot starve the rest, since each needs a dispatch, which
    waits with the rest.
16. **Cooperative workers give order, not preemption.** With one worker, anything waits for
    whatever runs. No policy changes that. The slow part must wait somewhere else, which is
    what deferring is for.
17. **Synchronous and deferred mean the same:** same refusals, conversions, conclusions. And
    nearly the same cost in waiting; where they differ, say so.

18. **Deadlines need a clock nobody sets.** They were taken from the time of day; setting it back
    while a connection waited kept that connection open past its limit. Elapsed time comes
    from a monotonic clock, always.
19. **Who waits for events must know how long the other side waits.** A limit that is enforced
    and not told turns "nothing yet" into a failure with unknown effect. Told, it is an
    ordinary answer. Tell what is *left*: what the queue took is gone, and a limit told whole is
    wrong by just that.

## Identity in time

20. **A name that may be used again carries its time.** Slot and serial, block and generation,
    process and unique number; and, below us, port pair and sequence number. They fail alike
    where the clock or counter stands still between two uses, or is made anew while the
    other side remembers the old order.
21. **Recovery is a transition with a stated cause, not a decay.** Each record has the one event
    that lowers it. "It has been quiet" and "it answered once" are not among them.

## Proportion

22. **Pay where it is used.** What a simple user does not need must not be linked, not only not
    called; and that has to be checked mechanically, because a build can undo it silently
    (ours did: 12 KB of a 52 KB program).
23. **Bounds are chosen with the machine, guarantees are not.** A smaller profile refuses sooner; it
    never answers with less than the contract says.
24. **A bound has a number, a test and an answer when reached.** "Reasonable" is none of these.
25. **Started is not running.** Creation succeeds before initialisation does. Who starts something
    waits for it to say it is ready or gone; otherwise a service is up with nobody in it.

## Going away

26. **Unload when it is proven, not when it is asked:** no session, no loan, no listing, no
    declared-ended party that could still call. Otherwise stay, and say why.
27. **Detection marks, the owner acts.** An end-of-task notice runs in the task that ends and must
    not wait; it marks and signals. Existence is confirmed afterwards by identity, not
    by address.

## Method

28. Explore the state space before integrating, with ghosts that count independently; make the
    mutant that breaks each rule. **A surviving mutant is a question:** the one
    that survived in the paging code led to a write past the end of a buffer, in code that
    passed all its tests under sanitizers.
29. Try unlike real cases early. Toy providers prove structure; CAMD and ARexx found principles 4
    and 14 at once.

## Where each is held to

| Principles | Evidence |
|---|---|
| 1, 2 | pool model, provider model |
| 3 | ledger model: every wrong serial on every slot in every state; 32-bit boundary; duplicates; former generations |
| 4, 14 | `tests/poc/providers` on hosted x86_64 and emulated m68k; targeted test and mutants |
| 5, 6, 8, 9, 10, 11 | ledger model, nine budgets, counts kept apart by the test; mutants for each rule |
| 7, 17 | provider model, parity test |
| 12 | paging test over buffer sizes and identifier lengths, sanitizers |
| 15, 16 | queue test; `tests/bench/load.py` (host) |
| 18 | `clock.script`: time set back during a wait, before and after the change (hosted) |
| 19, 20 | the trial below; ledger model |
| 4, 14, 19, 26 | `trial.py`: one provider source as C, D and A |
| 22 | `make check-plain`; sizes |
| 25 | `starttest` (AROS), `test_start` (host): every failure point of a start |
| 26, 27 | provtest, modhost (hosted, m68k emulated) |
| 13 | nothing: it is a limit |

The models are bounded: three openings, two or three calls, one timeout per configuration. Beyond
that these are arguments, not results.
