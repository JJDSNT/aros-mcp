#!/bin/sh
# tlsm68k_host.sh CAFILE - the host's side of tlsm68k.script.
set -u
out=$AROS_OUT; fails=0
if grep -q "no entropy" "$out/noent.log" 2>/dev/null; then echo "PASS without entropy.resource TLS refused: $(cat "$out/noent.log")"
else echo "FAIL without entropy.resource: $(cat "$out/noent.log" 2>/dev/null)"; fails=1; fi
python3 "$(dirname "$0")/tls_remote_check.py" "$1" --rounds 3 || fails=1
exit $fails
