# Two real providers on one contract

`twoprov` is one endpoint with two providers in processes of their own. A proof of concept:
tool names and shapes are no precedent, and nothing here is API.

| | CAMD | ARexx |
|---|---|---|
| nature | events that may never come | commands that cannot be taken back |
| immediate | list clusters, paged | none |
| waits for | a note, the time given, or nobody waiting | a reply, however long |
| cancelled | notices, gives the call back at once | keeps it: the message is the application's |
| effect | none | unknown unless answered |
| cannot end while | nothing | the application holds a message |
| native ownership | node and links of the task that made them | message, strings and reply port |

ARexx commands are a closed list in the program; no text of a client reaches a port. The
port of AROSTCP, used as a real application here, also takes `KILL`: that is what
the list is for.

`rexxhost` is an application with faults (late, kept, gone with a message). `sendmidi` sends
one note. `twoprov.script` is the run; the results are in
[the evidence](../../../AI_context/research/2026-11-30-provider-cost.md).
