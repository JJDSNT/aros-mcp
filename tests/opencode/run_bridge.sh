#!/bin/sh
# OpenCode pilot O3: the bridge on the host between the pinned engine and a native endpoint.
#
#   tests/opencode/run_bridge.sh OPENCODE_BINARY BRIDGE POSIX_SERVER [WORKDIR] [PYTHON]
#
# As run_pilot.sh (isolated HOME/XDG, 127.0.0.1 only, a throwaway password, the local fake model),
# plus POSIX_SERVER (build/posix_server) as the native endpoint on 127.0.0.1:18765 and BRIDGE
# (build/ocabridge, or its TSAN build) between them. CHECK: the script (default bridge_check.py;
# o51_check.py for O5.1, with POSIX_SERVER and POSIX_SERVER_TLS set); PARTS: its parts, if any.
set -eu
BIN=$1
BRIDGE=$2
NATIVE=$3
W=${4:-build/oc-bridge}
PY=${5:-build/oc-venv/bin/python}
HERE=$(cd "$(dirname "$0")" && pwd)
case $("$BIN" --version 2>/dev/null) in *2.4.5*) ;; *) echo "not opencode v2.4.5: $BIN"; exit 2 ;; esac
rm -rf "$W"
mkdir -p "$W/home/config" "$W/home/data" "$W/home/cache" "$W/home/state" "$W/work"
W=$(cd "$W" && pwd)
cat > "$W/work/opencode.json" <<'J'
{
  "provider": {
    "fake": {
      "npm": "@ai-sdk/openai-compatible",
      "name": "Fake",
      "options": { "baseURL": "http://127.0.0.1:18100/v1", "apiKey": "x" },
      "models": { "m": { "name": "m", "tool_call": true } }
    }
  },
  "model": "fake/m"
}
J
# OC_MCP_JSON: an "mcp" object added to the engine's config (auth_check.py)
if [ -n "${OC_MCP_JSON:-}" ]; then
  "${5:-build/oc-venv/bin/python}" -c 'import json,sys; p=sys.argv[1]; c=json.load(open(p)); c["mcp"]=json.loads(sys.argv[2]); json.dump(c,open(p,"w"),indent=1)' "$W/work/opencode.json" "$OC_MCP_JSON"
fi
PW=pilot-$$
(cd "$W/work" && HOME=$W/home XDG_CONFIG_HOME=$W/home/config XDG_DATA_HOME=$W/home/data \
  XDG_CACHE_HOME=$W/home/cache XDG_STATE_HOME=$W/home/state OPENCODE_SERVER_PASSWORD=$PW \
  exec "$BIN" serve --hostname 127.0.0.1 --port 4096 --print-logs --log-level info) > "$W/serve.log" 2>&1 &
PID=$!
"$NATIVE" 18765 600000 > "$W/native.log" 2>&1 &
NPID=$!
trap 'kill $PID $NPID 2>/dev/null; wait $PID $NPID 2>/dev/null || true' EXIT
i=0
until curl -s -o /dev/null -u "opencode:$PW" http://127.0.0.1:4096/api/info; do
  i=$((i + 1)); [ $i -lt 60 ] || { echo "engine did not start"; tail -20 "$W/serve.log"; exit 2; }
  sleep 0.5
done
NATIVE_LOG=$W/native.log WORK=$W "$PY" "$HERE/${CHECK:-bridge_check.py}" http://127.0.0.1:4096 "$PW" "$W/work" "$BRIDGE" 18765 18100 ${PARTS:-}
