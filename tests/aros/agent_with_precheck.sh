#!/bin/sh
# agent_with_precheck.sh LOGDIR SCHEMA - runs agent_discover.sh only once the host has seen an MCP
# endpoint announced and answering (discover_accept.py, kept in LOGDIR/precheck.log, out of the
# agent's sight). An endpoint that never came up makes the run invalid, not an agent's failure.
set -u
mkdir -p "$1"
here=$(cd "$(dirname "$0")" && pwd)
if ! python3 "$here/discover_accept.py" "$2" --within 150 > "$1/precheck.log" 2>&1; then
  echo "BENCH INVALID: no MCP endpoint announced and answering; the agent was not started"; cat "$1/precheck.log"; exit 3
fi
exec sh "$here/agent_discover.sh" "$1"
