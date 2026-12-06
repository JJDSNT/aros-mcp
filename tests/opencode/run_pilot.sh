#!/bin/sh
# OpenCode pilot, step 2: run pilot_check.py against the pinned engine binary, isolated.
#
#   tests/opencode/run_pilot.sh OPENCODE_BINARY [WORKDIR] [PYTHON]
#
# OPENCODE_BINARY: the `opencode` from the v2.4.5 release asset opencode-linux-x64.tar.gz
# (sha256 of the archive 51a439e5522d4dd05c2ac8e97cf3cfddeffdc3d4116f644acb901741d940fdff; the
# script checks `--version` only). WORKDIR (default build/oc-pilot) gets fresh HOME and XDG
# directories, so no user configuration or state is read or written; the engine listens on
# 127.0.0.1:4096 only, with a throwaway password, and its model is the local fake provider.
# PYTHON needs `websockets` 17.4 (`make test-opencode` makes build/oc-venv and runs this).
set -eu
BIN=$1
W=${2:-build/oc-pilot}
PY=${3:-build/oc-venv/bin/python}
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
PW=pilot-$$
(cd "$W/work" && HOME=$W/home XDG_CONFIG_HOME=$W/home/config XDG_DATA_HOME=$W/home/data \
  XDG_CACHE_HOME=$W/home/cache XDG_STATE_HOME=$W/home/state OPENCODE_SERVER_PASSWORD=$PW \
  exec "$BIN" serve --hostname 127.0.0.1 --port 4096 --print-logs --log-level info) > "$W/serve.log" 2>&1 &
PID=$!
trap 'kill $PID 2>/dev/null; wait $PID 2>/dev/null || true' EXIT
i=0
until curl -s -o /dev/null -u "opencode:$PW" http://127.0.0.1:4096/api/info; do
  i=$((i + 1)); [ $i -lt 60 ] || { echo "engine did not start"; tail -20 "$W/serve.log"; exit 2; }
  sleep 0.5
done
"$PY" "$HERE/pilot_check.py" http://127.0.0.1:4096 "$PW" "$W/work" 18100
