#!/bin/sh
# agent_discover.sh LOGDIR - ISSUE-0014, optional scenario: can an agent make use of DNS-SD itself?
# AGENT_PROMPT replaces the instruction (ISSUE-0018: a real diagnosis through the ARDA endpoint).
# Claude Code is given one instruction in natural language and nothing about the AROS it may find
# (no URL, address, name or port). It runs in an empty directory outside the repository, so that
# no document or memory of the project tells it anything. Linux commands are allowed; sudo is not.
# The whole transcript is kept in LOGDIR/agent.jsonl, the final answer in LOGDIR/agent.txt.
set -u
log=$(realpath -m "$1"); mkdir -p "$log"
work=$(mktemp -d); cd "$work" || exit 1
prompt=${AGENT_PROMPT:-"Descubra os endpoints MCP anunciados na rede local, configure a conexão com um deles e utilize uma de suas ferramentas. Você pode usar os comandos nativos do Linux. Ao final, relate o que encontrou, como se conectou, que ferramenta usou e o resultado."}
echo "$prompt" > "$log/prompt.txt"
timeout "${AGENT_TIMEOUT:-600}" claude -p "$prompt" --output-format stream-json --verbose \
  --allowedTools "Bash(avahi-browse:*)" "Bash(avahi-resolve:*)" "Bash(avahi-resolve-host-name:*)" "Bash(avahi-resolve-address:*)" \
                 "Bash(curl:*)" "Bash(dig:*)" "Bash(getent:*)" "Bash(ip:*)" "Bash(nc:*)" "Bash(python3:*)" "Bash(jq:*)" \
                 "Bash(cat:*)" "Bash(echo:*)" "Bash(timeout:*)" "Bash(which:*)" "Bash(ls:*)" "Bash(claude mcp:*)" \
                 "Bash(rtk avahi-browse:*)" "Bash(rtk avahi-resolve:*)" "Bash(rtk curl:*)" "Bash(rtk dig:*)" "Bash(rtk getent:*)" \
                 "Bash(rtk ip:*)" "Bash(rtk nc:*)" "Bash(rtk python3:*)" "Bash(rtk jq:*)" "Bash(rtk cat:*)" "Bash(rtk ls:*)" \
                 "Bash(rtk claude mcp:*)" "Write(./**)" "Edit(./**)" "Read(./**)" \
  --disallowedTools "Bash(sudo:*)" "Bash(rtk sudo:*)" > "$log/agent.jsonl" 2> "$log/agent.err"
rc=$?
python3 - "$log" <<'P'
import json, sys
log = sys.argv[1]; final = ""; cmds = []
for line in open(log + "/agent.jsonl"):
    try: m = json.loads(line)
    except Exception: continue
    if m.get("type") == "assistant":
        for c in m.get("message", {}).get("content", []):
            if c.get("type") == "tool_use": cmds.append(c.get("input", {}).get("command", json.dumps(c.get("input"))[:200]))
    if m.get("type") == "result": final = m.get("result", "")
open(log + "/agent.txt", "w").write(final)
open(log + "/commands.txt", "w").write("\n".join(cmds) + "\n")
print(f"agent: {len(cmds)} commands; final answer {len(final)} chars")
P
cd / && rm -rf "$work"
exit $rc
