#!/bin/sh
# OpenCode pilot O3, host side of tests/aros/ocae2e.script (run by tests/aros/run_hosted.py with
# AROS_HOST_TAP=1 once AROS wrote aros-done). Starts the pinned engine on the tap address
# 192.168.166.1:4096 with the lab password, isolated as run_pilot.sh, and runs aros_check.py.
#   env: OPENCODE (the v2.4.5 binary), AROS_OUT (from run_hosted.py), PY (default build/oc-venv/bin/python),
#   CHECK (default aros_check.py; app_check.py for the patched OpenCode app, ocapp.script)
set -eu
BIN=$OPENCODE
PY=${PY:-build/oc-venv/bin/python}
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/oca-aros.XXXXXX")
mkdir -p "$W/home/config" "$W/home/data" "$W/home/cache" "$W/home/state" "$W/work"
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
PW=pilot-aros-lab
# An engine left by an earlier run (killed before its trap) would answer in place of this one, with
# another working directory: refuse to start rather than test against it.
if curl -s -o /dev/null --max-time 2 http://192.168.166.1:4096/; then
  echo "FAIL 192.168.166.1:4096 already answers: an engine from an earlier run? Stop it by its PID."; touch "$AROS_OUT/host-done"; exit 2
fi
start_engine() {
  (cd "$W/work" && HOME=$W/home XDG_CONFIG_HOME=$W/home/config XDG_DATA_HOME=$W/home/data \
    XDG_CACHE_HOME=$W/home/cache XDG_STATE_HOME=$W/home/state OPENCODE_SERVER_PASSWORD=$PW \
    exec "$BIN" serve --hostname 192.168.166.1 --port 4096 --print-logs --log-level info) >> "$AROS_OUT/serve.log" 2>&1 &
  PID=$!
  i=0
  until curl -s -o /dev/null -u "opencode:$PW" http://192.168.166.1:4096/api/info; do
    i=$((i + 1)); [ $i -lt 60 ] || { echo "engine did not start"; exit 2; }
    sleep 0.5
  done
}
PID=
CPID=
trap 'kill $CPID 2>/dev/null || true; kill $PID 2>/dev/null || true; wait $PID 2>/dev/null || true; rm -rf "$W"; touch "$AROS_OUT/host-done"' EXIT
trap 'exit 143' TERM INT     # a stopped runner: the EXIT trap still stops the engine
start_engine
touch "$AROS_OUT/engine-up"     # ocapp.script starts the app only then: the port does not retry its first connect
# The checker may ask for an engine restart (ISSUE-0024 O8: runtime servers are lost and re-applied)
# by creating $AROS_OUT/engine-restart; the same engine, its work directory and config kept.
"$PY" "$HERE/${CHECK:-aros_check.py}" http://192.168.166.1:4096 "$PW" "$W/work" "$AROS_OUT" &
CPID=$!
while kill -0 $CPID 2>/dev/null; do
  if [ -f "$AROS_OUT/engine-restart" ]; then
    rm -f "$AROS_OUT/engine-restart"
    kill $PID 2>/dev/null; wait $PID 2>/dev/null || true
    start_engine
    touch "$AROS_OUT/engine-restarted"
  fi
  sleep 0.5
done
RC=0
wait $CPID || RC=$?
exit $RC
