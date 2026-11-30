# M0a evidence

Host: Linux x86_64, gcc 13.3.0, ASan and UBSan, warnings as errors.

| Command | Result |
|---|---|
| `make test` | 24672 checks, 0 failures |
| `make fuzz` (default seed); `build/fuzz 300000 2`; `build/fuzz 300000 77` | 300000 iterations each, no sanitizer report, every non-empty answer is strict JSON |
| `python3 -I tests/host/mutants.py` | 27 mutants, 0 survived |
| `python3 -I tests/host/differential.py build JSONTESTSUITE` | all `n_` refused, 93 of 95 `y_` accepted; 3000 integers agree with exact rational arithmetic |
| `python3 tests/host/wire.py build/posix_server SCHEMA_JSON` | 35 checks, 0 failures; answers validate against the official schema |
| `make size-m68k` (m68k-aros-gcc 6.5.0, `-m68000 -Os`) | text 18091, data 0, bss 0 |

The two refused `y_` files have duplicate keys. This is deliberate: duplicate
keys let two components read different values from one request.

## m68k size notes

Objects only: no libgcc helpers, transport or tools. Largest static frames:
`mcp_server_handle` 376 bytes, `header_eq` 328, `mcp_http_parse` 120. Recursion
exists only in schema validation (88 bytes per level) and checking, both bounded
by the JSON depth limit of 16. Not executed on m68k.

## Design choices

- No allocation in the core; every buffer comes from the caller.
- Schema subset is closed: an unknown keyword fails registration. Narrower than
  JSON Schema 2020-12, so this is not general schema support.
- Numbers are kept as text and converted exactly, without floating point.
- `Host` is checked against an allowlist in addition to the required `Origin` check.
- `cacheScope` private and `ttlMs` 0 on every cacheable result.
- Application errors (unknown tool, bad cursor) use HTTP 200; the specification
  does not fix that status. Revisit with the conformance tool.

## Known limits

- `subscriptions/listen` is missing (ISSUE-0005); tool security MUSTs are open (ISSUE-0010).
- Synchronous: no cancellation, timeout or concurrency (ISSUE-0002).
- Chunked request bodies get 501; RFC 9112 expects recipients to decode them.
- `Accept` may be absent or omit `text/event-stream` without rejection.
- Duplicate-key detection is quadratic in keys per object; bound it through the
  node and body limits on slow CPUs.
- Wrongly encoded tool error text (not UTF-8) yields a 500.
