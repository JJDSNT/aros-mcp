---
id: ISSUE-0029
title: "Corrective step on Ash's independent validation of 410340a (before O8(b) with O9 closes)"
status: done
priority: high
type: fix
owner: jaime
milestone: phase 2 (ISSUE-0024)
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: [ISSUE-0024]
---

# Why

Ash validated `410340a` independently, in QEMU x86_64 and on a Dell Latitude E6320 (real
hardware, SMP kernel, DNS-SD), with Clang and each machine's own SDK. Their positive evidence, their
findings and what they did not test are recorded as reported in
[the validation note](../research/2026-12-07-ash-validation-410340a.md). The maintainer asked for a
bounded corrective step on the findings before O8(b) with O9 closes. The step runs only the tests
aimed at the fixes and at the surfaces the 1.0.0 migration touches; the benches already passed are
not repeated.

# The findings and what was done

## 1. A wrong NATIVETOKEN waited until SECONDS ran out, with "refused 0"

- **Cause:** Ash's token did not have the form `McpCallCreate` accepts: 16 to 256 characters of
  `A-Za-z0-9-._~+/`, with `=` only at the end. The library refused it before anything was sent,
  so `mcpserver` never saw it and its refused count stayed 0. Every caller of the bridge died at
  creation, the reason was dropped, and the catalog waited 40 s for an answer that could not come,
  then retried. A well-formed wrong token was already handled: the endpoint's 401 stops the bridge
  (phase 1 and ocauth benches).
- **Fix (`oca_bridge.c`):**
  - each worker keeps its creation failure's reason;
  - when every caller is dead, the catalog notes "no native call can be made: <reason>" and stops
    at once (`OCA_STOP_NATIVE_CALLER`), not retried;
  - the host caller (`oca_caller_host.c`) refuses a token of the wrong form with the library's
    reason, so the host benches see what AROS sees.

## 2. Permanent and transient TLS failures were not told apart

- **Fix:**
  - the caller passes mbedTLS's reason and its verification flags (`MCPQC_TLS_WHY`,
    `MCPQC_TLS_FLAGS`; on the host, `mcp_tls_client_why` and `mcp_tls_client_flags`);
  - a failed verification (flags non-zero: wrong authority, wrong name, expired) is permanent: the
    bridge stops at the first listing (`OCA_STOP_NATIVE_CERT`), noting the reason and "check
    NATIVECA and NATIVENAME; not retried";
  - a handshake that fails with no verification result (not a TLS server, nothing in common, the
    network) stays transient: it is retried with backoff, and its note now names the reason.

## 3. mcpattach exited 0 after a terminal failure

- **Fix:**
  - `mcpattach` returns `RETURN_ERROR` (10) when the bridge stopped by itself for good: the
    engine's 401, the engine link not opened, the native 401, no native call possible, a
    certificate refused;
  - it returns `RETURN_FAIL` (20) when it cannot start, as before;
  - it returns 0 for an ordinary end: quit, Ctrl-C or `SECONDS`;
  - the exit is logged as `{"ev":"exit","stop":N,"rc":10}`. `ocabridge` on the host does the same.

## 4. Copies of the Bearer left in memory under our control

- **`oc_app_mcp_add` (patch 0003):**
  - the header's value is built in a buffer of the patch and wiped with volatile stores;
  - jansson's string of it is kept by reference and wiped in place once the request is queued,
    before it is freed.
- **The token buffers** of patches 0003 and 0004, of `mcpcall`, `ocabridge` and `ocamulti` are now
  wiped with volatile stores, which the compiler cannot drop.
- **Token files** are read unbuffered (`setvbuf(_IONBF)`): `mcpcall`, `oca_cred_read` and
  `oca_cred_write`, and `mcp_srvcfg_token`. Before, stdio's buffer kept a copy that was freed
  without being cleared.
- **Not ours, left as it is:** the port's network layer (`ocore/src/oc_net.c`) serialises the
  request body (`json_dumps`) and copies it into its job. Both copies are freed without being
  wiped. libcurl does not copy `POSTFIELDS`. A wipe-on-free for requests that carry a credential
  would belong upstream; that is a question for Ash, not a change here.

## 5. OpenCode4Aros 1.0.0

- **The pinned source:** `deps.sh` now pins `OpenCode-1.0.0-src.tar.gz`, sha256 `777535d9…8e1ede7`.
- **The crash handler:** `oc_aros_crash.c` is added to `PORTA` (mcpattach) and `POCORE` (the
  app). `oc_crash_task()` is a no-op unless the program installs the report; `mcpattach` does not.
- **The patches:** 0001 to 0004 were rebased onto 1.0.0. The rebase was a three-way merge from
  0.8.2 with no conflict; 0003 and 0004 carry the fixes of item 4. All five apply with plain
  `patch -p1` and with `git apply`, and give identical trees.

## 6. The new strings in the app's catalog

- **Patch 0005:**
  - adds the strings of 0001 to 0004 to `OpenCode.cd` as `MSG_AROS_*` and `MSG_SRV_*` (ids 141 to
    170), with German and Dutch entries;
  - remakes `strings.h` with the port's `tools/catcomp.py`;
  - `catcomp.py check` passes for both translations.
- **What goes through `T()`:** labels, buttons, the ASL title, the Access cycle, the AROS tools
  state and the status messages.
- **The list:** its entries keep English words, as `SERVERSLOG` records them and the benches read
  them; its display hook shows them in the user's language.
- **Left in English on purpose:** the bridge's own event texts, logs, and the unattended summary
  line.
- `make port-aros` now also makes `Catalogs/<language>/OpenCode.catalog`.
- **Review needed:** the German and Dutch entries were written here, not by native speakers.

# Tests (targeted)

- **Host, `fault_check.py`** (new; `run_bridge.sh` with `ocabridge`, engine v2.4.5): **10 passed,
  0 failed.** Checked:
  - the short token stops in 0.2 s, rc 10;
  - the wrong token gets a 401, stops, rc 10;
  - the wrong authority stops at the first listing with mbedTLS's reason ("the certificate is not
    from a trusted authority"), rc 10;
  - TLS against a plaintext endpoint is retried, with its reason named;
  - the engine's 401 gives rc 10;
  - an ordinary end gives rc 0;
  - the endpoint counted one refusal: the wrong token's, none for the short one.
- **Builds against 1.0.0:**
  - host `ocabridge` and `ocamulti`, under ASan and TSAN;
  - AROS x86_64 `mcpattach` and the patched app, with no warnings;
  - no undefined symbol (`oc_crash_task` defined, no `pthread_create`);
  - two catalogs made.
- **Host, `ocabridge` relinked against 1.0.0** (`oc_ws.c` and `oc_sys.c` of 1.0.0): `fault_check.py`
  10 passed, 0 failed again; `make check-multi` 24 passed under ASan and 24 under TSAN.
- **Host units:** `test_srvcfg` 45 checks, `test_oca` 47 checks.
- **Hosted AROS, `mcpattach` (`tests/aros/ocfault.script`, `aros_fault_check.py`): 12 passed, 0
  failed.** `mcpattach` 1.0.0, through mcp.library and mcptls.library. Checked:
  - paired, attached, quit: RC 0;
  - the short token: "no native call can be made: invalid token ...", not retried, RC 10;
  - the wrong token: the endpoint's 401, stopped, RC 10;
  - the wrong authority: one listing, then "the certificate is not from a trusted authority; the
    certificate failed verification", not retried, RC 10;
  - the engine's 401 (an expired session token): RC 10;
  - `mcpserver` at stop: "auth: bearer, refused 1", the wrong token's, none for the short one;
  - no credential in anything written on AROS.

  The first run did not count. The step script stopped at `mcpattach`'s RC 10 (AmigaDOS
  `FailAt` 10), before the `Echo` that records it; the bridge itself had stopped at once, with
  `{"ev":"exit","stop":4,"rc":10}`. The runner was stopped by its PIDs, the step now starts with
  `FailAt 21`, and the second run is the one above.
- **Hosted AROS, the patched 1.0.0 app (`tests/aros/ocapp100.script`, the O8(b) bench with `LANG
  deutsch`): 18 passed, 0 failed.** These are the O8(b) checks, on 1.0.0 with patches 0001 to
  0005:
  - `arda` and `aros` attached; `wrong` refused alone;
  - `late` waited, then attached;
  - three calls were answered in one turn;
  - `late` was removed;
  - the attachments came back by themselves after the engine's restart;
  - no secret was written;
  - every list rebuild took at most 2 ticks.

  The summary reads `lang deutsch: _Neue Sitzung`. The window is in German:
  [`img/oc100-status-deutsch.png`](../../examples/opencode4aros/img/oc100-status-deutsch.png)
  shows Quelle, Name, Zustand, Zugang, URL; Brücke, Verbunden, Fehler; Token-Datei, Zugang Direkt,
  Hinzufügen, Entfernen; AROS-Werkzeuge "nicht verbunden", Verbinden and Trennen. `SERVERSLOG`
  stayed English. MEM: 2.68 MB from before the bridge to the first attachment, 4.45 MB once `late`
  had attached and a call had run (whole-system `AvailMem` differences, as in O8(b)). No
  "Insufficient randomness" this run.

## 7. A Brazilian Portuguese catalog (asked for by the maintainer, same day)

- **Patch 0006** adds `portuguese-brazil.ct`: all 170 strings, the port's 140 and the 30 of 0005,
  in ISO-8859-1.
- **The name** is AROS's own for the language (`LOCALE:Languages/portuguese-brazil.language`),
  so it does not share the `deutsch`/`nederlands` naming question below.
- **Shortcut letters** are unique within each window.
- **Attach and Detach** are "Anexar" and "Desanexar", apart from Conectar and Desconectar.
- **Checks:** `catcomp.py check` passes. `make port-catalogs` makes the catalog, the same bytes as
  `catcomp.py` on its own. The six patches apply in order to a fresh 1.0.0 tree and give the same
  tree as the rebase.
- **The app binary does not change** (0006 adds only the `.ct` file).
- **Hosted:** `ocapp100.script` with `deutsch` replaced by `portuguese-brazil` (and the catalog
  copied as `OpenCode.pt.catalog`): 18 passed, 0 failed. The summary reads `lang
  portuguese-brazil: _Nova sessão`.
- **Capture:**
  [`img/oc100-status-ptbr.png`](../../examples/opencode4aros/img/oc100-status-ptbr.png): Origem,
  Nome, Estado, Acesso; Ponte, Conectado, Erro; Arquivo do token, Direto, Adicionar, Remover;
  Ferramentas do AROS "não anexadas", Anexar, Desanexar. The texts fit in the 800x600 window.

# Observations

- **Two "Verbinden" in German:** the German entries give "Verbinden" both for the port's Connect
  and for Attach (AROS tools). The native speaker's review should settle it.
- **Catalog names:** the port's catalogs are named `deutsch` and `nederlands`, but AROS's own
  languages are `german` and `dutch` (`LOCALE:Languages`). With Locale prefs set to German, AROS
  may not find `Catalogs/deutsch` without `LANG deutsch`. That is the port's choice, to be raised
  with Ash; the bench passes `LANG deutsch` explicitly.

# Not done here

- Ash's untested items are not covered by this step: direct mode, DNS-SD at run time, m68k, and
  SMP beyond the Dell. The exception is the patched app running, which was run here, on hosted
  AROS only.
- The phase 1, O8(a) and O8(b) benches are not repeated.
