# The OpenCode bridge's two TLS stacks: evaluation (2026-12-06)

Question from the maintainer: the bridge (`examples/opencode4aros/server`) uses libcurl over OpenSSL
for the engine's WebSocket (`ws://`, `wss://`) and `mcptls.library` (mbedTLS 3.6.7 from AROS
Ports) for a TLS native endpoint. Can `mcptls.library` serve the WebSocket too, directly or through
curl's TLS backend? Weigh size, memory and m68k performance. **No change of architecture now**:
alternatives only. This extends the central record,
[shared-tls-infrastructure.md](shared-tls-infrastructure.md), and does not repeat it.

## Measured (m68k, gcc 6.5 b35, `m68k-aros-size`, text + data + bss loaded)

| Program | Contents | Loaded |
|---|---|---|
| `st_crt` | C runtime only | 6.5 KB |
| `st_ssl` | + OpenSSL (RAND, socket BIO, what that pulls) | 2.64 MB |
| `st_curl` | + libcurl 8.21 over OpenSSL | 3.90 MB |
| `mcpattach` | the bridge, Zune, curl, OpenSSL | 3.94 MB (6.5 MB file, unstripped) |
| `mcptls.library` | mbedTLS 3.6.7, client and server | 337 KB (shared, loaded on demand) |

- The bridge's own code is about 40 KB. Curl and OpenSSL are 99% of `mcpattach`.
- OpenSSL's data segment alone is about 0.8 MB, copied per program: AROS has no shared text
  between processes for a static link.
- On x86_64, `mcpattach` is 9.5 MB unstripped and 4.9 MB stripped; `mcptls.library` is 650 KB.
- **Load times** (emulated 68030 at max speed, from the staged bench's markers): `st_crt` reached
  `main` 0.6 s after it was started, `st_ssl` 1.8 s after. Boot was 27 s.
- **Memory:** an `mcptls` instance reserves an arena (580 KB reserved, 56 KB peak in T5, tunable
  by heap size). OpenSSL's heap use per connection was not measured here.
- **Handshake on m68k:** mbedTLS took about 20 s (T1, measurement build, ECDHE). OpenSSL was
  built `no-asm` and was not measured. No reason to expect it to be faster on a 68030.
- **No TLS at all on today's m68k image** (no `entropy.resource`): either stack refuses there.
  The question is size and the future, not a working path today.

## Where the duplication matters

- **`mcpattach` standalone:** curl and OpenSSL are its bulk. `mcptls.library` loads only if the
  native endpoint uses TLS, and loopback normally does not. A typical m68k run therefore loads
  one stack, OpenSSL, of 3.9 MB; it does not load two.
- **The patched OpenCode app:** the port links curl and OpenSSL for its own HTTP. The bridge adds
  nothing there except `mcptls.library` when the native side is TLS. Changing curl's TLS backend
  in the app means diverging from the port's build; that is the port's decision.
- **Two engines, two trust policies:** a CA file for curl and another for mcptls. Both verify;
  operationally it is two configurations.

## Alternatives

### A. Status quo: curl over OpenSSL (contrib), `mcptls.library` for the native side

- **For:**
  - the port's own build, as is;
  - contrib's maintained patches;
  - tested (O5.1: WSS right and wrong CA).
- **Against:** 3.9 MB loaded on m68k; two TLS engines when both legs use TLS.
- **Cost:** none.

### B. curl over mbedTLS (curl's own mbedTLS backend), static, from the same AROS Ports sources

- curl supports mbedTLS 3.x as a backend (`--with-mbedtls --without-openssl`). That would remove
  OpenSSL from `mcpattach`. The estimate for m68k is about 1.0 to 1.3 MB loaded: curl alone plus a
  client-profile mbedTLS of about 300 KB. To be measured.
- **For:**
  - one TLS engine family;
  - one trust format;
  - about 2.5 MB less on m68k;
  - no change to curl's code;
  - `deps.sh` only.
- **Against:**
  - still a second copy of mbedTLS in memory when `mcptls.library` is open, about 300 KB;
  - curl's mbedTLS backend seeds its own CTR_DRBG from mbedTLS's entropy. On AROS that must be
    the Ports recipe's native entropy hook (it must fail loudly without `entropy.resource`); to be
    verified;
  - contrib's curl patch targets the OpenSSL build;
  - the app would stay on OpenSSL (the port's choice), so the two programs differ.
- **Cost:** small to medium. A `deps.sh` variant, mbedTLS built for curl, the O5.1 WSS checks,
  and m68k staged probes (`st_curl` against mbedTLS).

### C. A curl TLS backend over `mcptls.library`

- curl's TLS layer (`lib/vtls`, `struct Curl_ssl`, about 30 hooks) is internal. A backend that
  calls the library would be a patch to curl, carried for every curl release.
- `mcptls.library` today returns an `mcp_transport` driven by mcp.library's loop (`mcp_tio`).
  curl needs a neutral, stepwise session API instead (handshake, read and write with
  WANT_READ/WANT_WRITE, pending bytes, close) and ALPN/SNI controls. That is exactly what TLS-R4
  and TLS-R5 of the shared record plan to extract.
- **For:**
  - one TLS engine in memory, shared;
  - the smallest `mcpattach` that keeps curl: about 0.7 to 0.9 MB, estimated.
- **Against:**
  - a private curl patch;
  - a new ABI on a library whose ABI is provisional;
  - premature until R4/R5.
- **Cost:** high. Do it after the shared TLS work defines the neutral API, if at all.

### D. No curl in the bridge: WebSocket over mcp.library's own HTTP and `mcptls.library`

- The core has an HTTP client, transports, and a TLS client through mcptls. RFC 6455 client
  framing is small. The key and masks would come from `getentropy()`, which fails loudly.
- **For:**
  - smallest by far: the bridge plus the shared library;
  - one engine;
  - one trust policy.
- **Against:**
  - it is a second WebSocket implementation. The earlier `oca_ws` was withdrawn for its
    randomness; the decision then was to use the port's `oc_ws` and leave a shared WebSocket
    service to aros-websockets;
  - it would also put the core's transport into a role (a long-lived duplex stream) it was not
    designed for.
- **Cost:** medium, and it reverses a recorded ownership decision. Not recommended unless
  aros-websockets declines the role.

### E. A shared WebSocket service (aros-websockets) over the shared TLS

- The bridge becomes a client of a system WebSocket service, which uses the shared TLS (the
  successor of `mcptls.library`). Zero crypto in the bridge, one engine system-wide.
- **Against:** it depends on another project's timeline and API.
- **Cost:** on the bridge, small (`oca_link` is the only transport-aware file). On the service,
  outside this repository.

## Recommendation (for review)

1. **Now:** keep A. The bridge's architecture already isolates the transport in `oca_link`, so
   any later choice touches one file.
2. **Next, cheap, measurable:** prototype B for `mcpattach` only, behind a `deps.sh` switch:
   - measure size, load time and RAM with the staged m68k probes;
   - verify curl's mbedTLS entropy path fails loudly without `entropy.resource`.

   This removes about 2.5 MB on m68k without touching curl's code or the port.
3. **Later:** C or E once TLS-R4/R5 define the neutral session API and its owner. Prefer E if
   aros-websockets offers the service; C only if a curl-based client must stay.
4. **Not recommended:** D, for ownership reasons, unless the WebSocket owner declines.

## Direct-mode authentication and mcptls

ADR 015 keeps `mcptls.library` as the endpoint's TLS: the server side exists (T3) and a Bearer
token is refused over plaintext by default. Nothing in the authentication needs curl or OpenSSL.
