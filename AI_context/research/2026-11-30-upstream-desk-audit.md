# AROS upstream desk audit

Source reading only, `upstream/master` `83004d5cc9f5b3703d531c26f421d45d7a35f9fb`
unless noted. Nothing was built or run.

| Question in docs/decisions.md | Found |
|---|---|
| Regex in libc | `compiler/crt/posixc/regex/` (POSIX). JSON Schema `pattern` has different syntax, so availability does not settle it. The core rejects `pattern` at registration |
| Native TLS | `workbench/libs/mbedtls/` port present. Server-side use not checked |
| `NP_ExitCode` | Stored in `rom/dos/createnewproc.c:479`, called at `:891` on the process exit path. Abnormal termination not checked |
| DNS-SD | `workbench/network/mdns/dnssd/` and `dnssd_*` sources present |
| pthread | `compiler/pthread/` seen in local checkout `95a501ff47`, an older tree |
