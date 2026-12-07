---
id: ISSUE-0028
title: "Hosted AROS: libcurl's OpenSSL backend once found no random bytes for a WebSocket mask"
status: open
priority: low
type: observation
owner: jaime
milestone: none
created_at: 2026-12-07
updated_at: 2026-12-07
blockers: []
depends_on: []
---

# Why

Seen once, during the ISSUE-0024 O8(b) bench. It is recorded apart, so as not to widen O8(b), and
because entropy on AROS is aros-matter's subject (aros-matter ISSUE-0011, entropy.resource). By
decision, applications and AROSTCP get randomness through standard C functions, and seeding
belongs to the consumer: nothing here is to be worked around in this project.

# Evidence (2026-12-07, hosted AROS x86_64, master image of `aros-build-mcpmaster-hosted`)

- **`tests/aros/ocapp8b.script`, run 3** (18 passed, 0 failed): the patched app's remote bridge
  had three attachments, each with its own engine WebSocket (libcurl over OpenSSL). `mcp_hub` held
  a TLS client connection to a local `mcpserver` as well.
- **One engine link (`aros`) was closed once** with `send: Insufficient randomness; again in
  500 ms`. libcurl's OpenSSL backend reports this when `RAND_bytes` fails. Here it was making a
  WebSocket frame's mask.
- **Only that link fell.** It reconnected after 500 ms, as designed, and the run passed.
- **Not seen** in runs 1 and 2 of the same bench, in the phase 1 hosted benches (24 checks, 12
  bridges), or in the host benches.
- **Logs** are kept in the session's scratch directory (`h-o8b-run3-pass`), not in the repository.

# Questions

- Does OpenSSL's DRBG on AROS fail when several tasks draw at once (the app's task, the bridge
  process, `mcp_hub`'s workers), or when it reseeds?
- Does it depend on how fast entropy.resource refills on hosted AROS?
- Would a long run with several links reproduce it? That would be a bench of its own: many
  WebSocket frames from three tasks.

# Next

- Bring the evidence to aros-matter ISSUE-0011 when that front resumes. This needs the
  maintainer's coordination.
- Meanwhile the bridge's behaviour is the right one: a failed send closes that link only, and the
  link reconnects with backoff.
