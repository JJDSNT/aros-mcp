#!/bin/sh
# tlslib_host.sh CAFILE - the host's side of tlslib.script: the refusal without mcptls.library,
# then both TLS endpoints checked at the same time.
set -u
out=$AROS_OUT; fails=0; d=$(dirname "$0")
if grep -q "no mcptls.library" "$out/nolib.log" 2>/dev/null; then echo "PASS without mcptls.library a TLS endpoint is refused: $(cat "$out/nolib.log")"
else echo "FAIL without mcptls.library: $(cat "$out/nolib.log" 2>/dev/null)"; fails=1; fi
t=$(mktemp -d)
python3 "$d/tls_remote_check.py" "$1" --port 8765 --rounds 5 > "$t/a" 2>&1 & a=$!
python3 "$d/tls_remote_check.py" "$1" --port 8766 --rounds 5 > "$t/b" 2>&1 & b=$!
wait $a || fails=1
wait $b || fails=1
sed 's/^/[8765] /' "$t/a"; sed 's/^/[8766] /' "$t/b"; rm -rf "$t"
exit $fails
