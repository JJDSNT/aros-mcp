---
id: ISSUE-0026
title: "OpenCode4Aros app: a second launch in one hosted AROS boot hangs or crashes"
status: open
priority: medium
type: bug
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

Found during ISSUE-0024 O7 and recorded separately, by decision, so as not to widen O7's scope.
The patched OpenCode4Aros app, launched more than once from one AmigaDOS script in one hosted AROS
boot, hangs or crashes on a later launch. Benches therefore launch the app once per boot.

# Evidence (2026-12-07, hosted AROS x86_64, master image of `aros-build-mcpmaster-hosted`)

- **`tests/aros/ocapp7.script`, runs 3 and 4 (0001 + 0002):** the second launch crashed at its
  end.
  - `Trap signal 11`, `Hardware bus fault/address error`, in `FWriteChars` (dos.library).
  - The `FileHandle` it read held the shell's split command line (`"SSWORD\0p"`, from `PASSWORD
    pilot-...`): a handle used after its memory was freed and reused.
  - In run 2 of the same script, both launches completed.
- **`tests/aros/ocapp7rep.script`** (`OpenCode ... STATUS SECS 20`, twelve times in one boot):
  - **0001 + 0002, with `NODISCOVER`** (so almost none of O7's code ran): the second launch hung.
    The serial log repeated `[DoPkt] task 'C:OpenCode': BAD handler port ... (action 87)`, that is
    writes (`ACTION_WRITE`) to a handle whose handler is gone;
  - **0001 alone (the control, no O7 code):** the fourth launch hung, with nothing logged.
- Logs were kept in the session's scratch directories (`h-o7-run3`, `h-o7-run4`, `h-o7rep-1`,
  `h-ctl`). They are not in the repository.

# Ruled out

- **The app's child processes** do not close its streams. `oc_task_start` passes `NP_Output` with
  `NP_CloseOutput FALSE`. The worker runner passes `BNULL` streams that it does not close. The
  bridge's process and `mcp_watch`'s leave the defaults, which open `NIL:`.
- **The arguments:** `args` and the `ReadArgs` template agree (27 entries).

# Open questions

- What outlives a launch? Candidates:
  - a process of the app's libraries (libcurl, posixc, the port's network task) that is not joined;
  - a library's per-opener state;
  - a handle of the shell's redirection closed twice.
- Whether it happens on m68k, and with the unpatched port.
- **Next step, when taken up:** list the system's tasks (`Status`) after the first launch ends,
  and run the control with a single launch per boot repeated, to tell the app from the boot.

# Disposition

Maintainer, 2026-12-07: kept as a pending item, to be evaluated before phase 2 is concluded.

# Workaround in benches

One app launch per boot: `ocapp7.script` and `ocapp7nd.script`.
