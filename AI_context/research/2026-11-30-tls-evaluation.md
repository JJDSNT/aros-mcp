# TLS server on AROS: evaluation

Purpose: evidence for a **generic** change of the AROS mbedTLS port, not a private
need of this project. An external TLS gateway stays an option for small machines.

## Set-up

mbedTLS 3.6.7 and the port's sources from AROS upstream `83004d5cc9`, built three
ways with `tests/tls/build-mbedtls.sh`: the AROS configuration (`cli`), plus
`MBEDTLS_SSL_SRV_C` (`srv`), plus variants below. x86_64: hosted AROS, WSL2, times
vary with host load (the m68k emulator ran beside some runs). m68k: `-m68020
-msoft-float`, Amiberry A3000, 68030, 2 MB chip and 16 MB fast, `cpu_speed=max`,
host unable to keep full speed. **m68k times are of that emulator, not of a real
68030**; compare them with each other only. Keys: throwaway, ECDSA P-256, RSA 2048.
`tlsbench` joins client and server by memory, so no network is in the times.

## Does it work

Hosted AROS against OpenSSL 3.0.13 (`interop.script`, `interop.sh`): AROS as server
with TLS 1.2 and 1.3, ECDSA and RSA, certificate verified by the peer; TLS 1.1
refused; AROS as client of `s_server` (1.2, 1.3), wrong CA refused. All as expected.
m68k: TLS 1.2 handshakes complete in `tlsbench`; TLS 1.3 does not (see entropy).
No handshake over a network was made on m68k.

## Cost of MBEDTLS_SSL_SRV_C

| | x86_64 | m68k |
|---|---|---|
| objects that change in libmbedcrypto, libmbedx509 | 0 | 0 |
| libmbedtls.a, bytes | 144802 to 169930 | 100142 to 118654 |
| TLS **client-only** program, text | +13552 | +11492 (317250 to 328742) |
| client and server program, text | | 331496 |
| `sizeof(mbedtls_ssl_config)` | 208 to 216 | 112 to 118 |
| `sizeof(mbedtls_ssl_context)` | 400, unchanged | 214, unchanged |

The last two archives are `-m68020` builds. libssh, sshd, FIDO and the tools link
crypto only as far as a text search shows, and that is byte for byte the same.
No user of `mbedtls/ssl.h` was found in the tree besides the port. A TLS client pays
about 11 KB on m68k without using the server: mbedTLS refers to both.

## Memory and stack, per connection

| Build | heap peak client / server | stack client / server |
|---|---|---|
| x86_64 srv, TLS 1.3 ECDSA | 55050 / 53576 | 5400 / 5024 |
| x86_64 srv, TLS 1.2 RSA | 46492 / 43476 | 3448 / 3424 |
| x86_64 low (4 KB out, variable buffers, max fragment), TLS 1.3 ECDSA | 31060 / 29000 | 5224 / 5328 |
| m68k srv, TLS 1.2 ECDSA | 40590 / 36787 | 2070 / 2138 |
| m68k low, TLS 1.2 ECDSA | 29745 / 27949 | 2082 / 2118 |

Our loop allows 8 connections: about 430 KB more at 54 KB each. A 4 MB machine was
not run.

## Handshake time

| Build | ECDSA TLS 1.2 client / server | RSA TLS 1.2 client / server |
|---|---|---|
| x86_64 srv | 31.5 / 12.7 ms | 6.0 / 11.7 ms |
| x86_64 srv + `MBEDTLS_ECP_NIST_OPTIM` | 8.7 / 5.5 ms | 5.3 / 11.7 ms |
| m68k srv | 23.9 / 11.6 s | 4.1 / 11.7 s |
| m68k srv + `MBEDTLS_ECP_NIST_OPTIM` | 8.6 / 4.8 s | 4.1 / 11.7 s |

One round on m68k; the server figure varied (11.6 and 8.9 s in two builds that do
not differ there), so do not read it closely. 64 KB through both sides: 0.84 s on
m68k. The option is off in the AROS configuration and costs 3324 bytes in
libmbedcrypto.a on m68k.

## Entropy

- Hosted: seeded in 0 to 5 ms.
- m68k: `entropy.resource` **ABSENT** in the image used (`entropyprobe`). In upstream
  the m68k boot makefiles do not name it, while all-unix, i386-pc, x86_64-pc, raspi
  and riscv64 ones do. mbedTLS fails loudly as designed, so no TLS at all there, and
  PSA does not start, which TLS 1.3 needs. Times above used a fixed seed, for timing only.
- With the resource present, a machine without a hardware source has the software
  collector only: addresses, list heads, scheduler counters, free memory, some
  jitter. Its comment says it does not pretend to be strong. How good it is on an
  Amiga that boots alike every time must be answered **before** keys are made there.

### Who depends on it (maintainer's remark)

AROSTCP does use this entropy, but not directly: `kern_random()` calls the C
runtime's `arc4random_buf()`. Read in upstream `83004d5cc9`, not run:

| Consumer | Path | Without `entropy.resource` |
|---|---|---|
| AROSTCP (ISN key, SYN cookies, ports, IP IDs, temporary IIDs) | `arc4random_buf()` | **silent** fallback |
| mdnsd | `arc4random()` | silent fallback |
| timesyncd nonce | `GetEntropy()` | own fallback |
| `getentropy()` | `GetEntropy()` | EIO |
| mbedTLS | `GetEntropy()` | fails |

The fallback (`compiler/crt/stdc/__arc4random.c`) is a xorshift128 built anew at
**each call** from `time()` in seconds, a stack address, the library base, the task
and a per-base counter. It cannot report failure. So where the resource is absent,
as in the m68k image, the stack's "unpredictable" values rest on it. That is a wider
matter than TLS. Not shown: an actual prediction of a value.

Consequences for mbedTLS: it must not move to `arc4random_buf()`, which would turn a
loud failure into weak keys. `getentropy()` is the indirect path that still fails.

The resource is small: its C files are 1968 bytes of text for m68k (`-m68000 -Os`,
without the module glue), and the two 512 KB ROM images have blank runs of 29724 and
41268 bytes. Presence alone is not quality: the software collector reads no fine
clock, and outside its test nobody calls `AddEntropy()`, though it exists to be fed.
Packet arrival, keyboard, disk and fine timer readings are candidates to study.

## Certificates and clock

A certificate made moments earlier was "in the future": the image has no time zone
set, so `time()` took local time for UTC. The C library does apply the locale's
offset; this is configuration. Certificates need a right clock and zone.

## Existing problem found: installed configuration

The SDK installs mbedTLS's stock `mbedtls_config.h`; the libraries are built with
`mbedtls_aros_config.h`, which is not installed. A program that includes
`<mbedtls/ssl.h>` from the SDK sees `mbedtls_ssl_context` of 568 bytes where the
library uses 400 (x86_64; m68k 330 and 214), and `mbedtls_ssl_config` 392 against
208. Members can therefore lie elsewhere. In-tree users pass the configuration and
are safe. Consequences in a running program were not tested.

## Upstream candidates

| # | Change | Evidence | Open |
|---|---|---|---|
| U1 | `MBEDTLS_SSL_SRV_C` | above | is +11 KB for client-only programs acceptable on m68k |
| U2 | `MBEDTLS_ECP_NIST_OPTIM` | 2.8 to 4 times faster ECDSA client | side effects on libssh and FIDO, which use these curves |
| U3 | install the configuration the libraries use | sizes above | how: as the default header, or a wrapper |
| U4a | `entropy.resource` in the m68k boot | absent; TLS impossible, AROSTCP on a silent fallback; about 2 KB | module glue size; only `arch/m68k-amiga` was read |
| U4b | feed `AddEntropy()` and a finer clock | no caller found; collector read | how much entropy it really gives; U4a without it is presence, not quality |

U4a must not be proposed alone: it would turn the refusals of mbedTLS and
security.library into successes without shown entropy. Its contract, consumers and
sources are studied independently in aros-matter ISSUE-0011.

Each is independent of this project. None is proposed yet. U1 without U4a gives
m68k nothing.

## Not done

Low-memory machine, real 68030 or 68000, concurrent handshakes, session
resumption, cost of certificate chains, threads (`MBEDTLS_THREADING_C` is off).
