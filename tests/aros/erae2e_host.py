#!/usr/bin/env python3
"""erae2e_host.py - ISSUE-0021 D3, the host side of erae2e.script. Run with build/era-venv's Python
(the Python SDK 2.3.0), node_modules in build/era-node (the TypeScript SDK), and the `claude` CLI on
PATH (Claude Code's own MCP client), with AROS_HOST_TAP=1 so that the host reaches 192.168.166.2
and Claude Code reaches its API. Checks the AROS logs (AROS calling AROS), then calls the AROS
endpoints from the host. Claude Code gets a throwaway --mcp-config with --strict-mcp-config: the
user's own MCP configuration is neither read nor changed."""
import asyncio, json, os, re, shutil, subprocess, sys, tempfile, time

out = os.environ["AROS_OUT"]
here = os.path.dirname(os.path.abspath(__file__))
root = os.path.join(here, "..", "..")
node_dir = os.environ.get("ERA_NODE", os.path.join(root, "build", "era-node"))
AROS = "192.168.166.2"
fails = 0


def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f"  [{' | '.join(str(info).strip().splitlines())[:500]}]" if info else ""), flush=True)
    fails += not ok


def log(n):
    p = f"{out}/{n}.log"
    return open(p, errors="replace").read() if os.path.exists(p) else ""


def runs(n):
    return [dict(re.findall(r"(\w+)=(\S*)", l.split(" answer=")[0])) | {"answer": l.split(" answer=", 1)[-1]}
            for l in log(n).splitlines() if l.startswith("run=")]


# ---- AROS calls AROS (eracall: one call kept across runs) ----
EXP = {  # log: (era, probes, inits, legacy shape) or "refused"
    "d-auto": (1, 1, 0, False), "d-modern": (1, 0, 0, False), "d-legacy": (2, 0, 1, True),
    "m-auto": (1, 1, 0, False), "m-modern": (1, 0, 0, False), "m-legacy": "refused",
    "dt-auto": (1, 1, 0, False), "dt-modern": (1, 0, 0, False), "dt-legacy": (2, 0, 1, True),
    "mt-auto": (1, 1, 0, False), "mt-legacy": "refused",
}
PLAIN_ONLY = os.environ.get("ERA_PLAIN_ONLY") == "1"      # m68k: no TLS (no entropy), no Internet
if PLAIN_ONLY:
    EXP = {k: v for k, v in EXP.items() if "t-" not in k}
# Free memory is the system's: on m68k AROSTCP holds closed connections (TIME_WAIT) in steps of
# about 132 KB and frees them later, in every era alike (eramem.script, ISSUE-0021 D3). The window
# of 5 runs may land on one step there; the call itself allocates nothing per run.
SLACK = 160 * 1024 if PLAIN_ONLY else 4096
for name, e in EXP.items():
    r = runs(name)
    where = ("dual" if name[0] == "d" else "modern-only") + (", TLS" if "t-" in name else "")
    mode = name.split("-")[1]
    if e == "refused":
        check(f"AROS -> AROS {where}, {mode}: refused at initialize (MCPR_ERA, HTTP 400), nothing sent, every run",
              len(r) == 4 and all(x["outcome"] == "15" and x["effect"] == "0" and x["status"] == "400" for x in r), log(name))
        continue
    era, probes, inits, legacy = e
    ok = len(r) == 4 and all(x["outcome"] == "1" and x["kind"] == "1" and x["era"] == str(era) and x["probes"] == str(probes)
                             and x["inits"] == str(inits) for x in r)
    shape = all(('"resultType"' in x["answer"]) != legacy for x in r[1:])
    check(f"AROS -> AROS {where}, {mode}: 4 runs, era {'legacy' if era == 2 else 'modern'}, probes {probes}, initialize {inits}, "
          f"{'legacy' if legacy else 'modern'} results", ok and shape and "volumes" in r[1]["answer"], log(name))
    m = re.search(r"memory before (\d+) after (\d+), probes (\d+) inits (\d+)", log(name))
    check(f"  5 more runs: memory back, still probes {probes}, initialize {inits}",
          bool(m) and int(m.group(2)) + SLACK >= int(m.group(1)) and m.group(3) == str(probes) and m.group(4) == str(inits), m.group(0) if m else log(name)[-200:])
check("mcpcall MCP_ERA=legacy against the dual endpoint", "ERA legacy probes 0 inits 1" in log("mcpcall-legacy") and "RESULT:" in log("mcpcall-legacy"), log("mcpcall-legacy"))
check("mcpcall MCP_ERA=auto against the modern-only endpoint", "ERA modern probes 1 inits 0" in log("mcpcall-auto") and "RESULT:" in log("mcpcall-auto"), log("mcpcall-auto"))

# ---- the host's reference clients against AROS ----
from mcp import Client


async def py_mode(url, mode):
    async with Client(url, mode=mode, read_timeout_seconds=20) as c:
        names = [t.name for t in (await c.list_tools()).tools]
        r = await c.call_tool("list_volumes", {})
        return c.protocol_version, names, r.is_error, "".join(x.text for x in r.content if getattr(x, "type", "") == "text")


for port, conf in ((8765, "dual"), (8766, "modern-only")):
    url = f"http://{AROS}:{port}/mcp"
    for mode in ("legacy", "auto", "2026-07-28"):
        try:
            v, names, err, text = asyncio.run(asyncio.wait_for(py_mode(url, mode), 60))
            res = (v, names, err, text[:80])
        except BaseException as e:
            res = None; why = f"{type(e).__name__}: {e}"
        refused = conf == "modern-only" and mode == "legacy"
        want = "2025-11-25" if mode == "legacy" else "2026-07-28"
        if refused:
            check(f"Python SDK client -> AROS {conf}, {mode}: refused, as expected", res is None, res)
        else:
            check(f"Python SDK client -> AROS {conf}, {mode}: {want}, list_volumes called",
                  res is not None and res[0] == want and "list_volumes" in res[1] and not res[2] and "volumes" in res[3], res or why)
    shutil.copy(os.path.join(root, "tests", "host", "era_ts_client.mjs"), os.path.join(node_dir, "era_ts_client.mjs"))
    p = subprocess.run(["node", "era_ts_client.mjs", url], capture_output=True, text=True, timeout=120, cwd=node_dir)
    try: ts = json.loads(p.stdout.strip().splitlines()[-1])
    except Exception: ts = {"ok": False, "error": (p.stdout + p.stderr)[-300:]}
    if conf == "dual":
        check("TypeScript SDK client (legacy) -> AROS dual: tools/list, tools/call, no session minted",
              ts.get("ok") and ts.get("version") == "2025-11-25" and "list_volumes" in ts.get("tools", []) and not ts.get("session")
              and "volumes" in (ts.get("call") or {}).get("text", ""), {k: ts.get(k) for k in ("ok", "version", "session", "error")})
    else:
        check("TypeScript SDK client (legacy) -> AROS modern-only: refused, as expected", not ts.get("ok"), ts.get("error"))

# ---- Claude Code's own MCP client, natively ----
claude = shutil.which("claude")
if PLAIN_ONLY:
    pass
elif not claude:
    check("Claude Code CLI available", False, "no claude on PATH")
else:
    ver = subprocess.run([claude, "--version"], capture_output=True, text=True).stdout.strip()
    print(f"info Claude Code {ver}", flush=True)
    import socket, threading

    def relay(listen_port, target, record):
        """A TCP relay on 127.0.0.1: copies bytes both ways and keeps what the client sent; only the
        Host header is set to the endpoint's own (it checks Host, against DNS rebinding)."""
        srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("127.0.0.1", listen_port)); srv.listen(16)
        theirs = f"Host: {target[0]}:{target[1]}".encode()
        def pipe(a, b, keep):
            try:
                while True:
                    d = a.recv(65536)
                    if not d: break
                    if keep is not None:
                        keep.append(d)
                        d = re.sub(rb"(?im)^host: 127\.0\.0\.1:\d+", theirs, d)
                    b.sendall(d)
            except OSError: pass
            finally:
                for x in (a, b):
                    try: x.shutdown(socket.SHUT_RDWR)
                    except OSError: pass
        def serve():
            while True:
                c, _ = srv.accept()
                u = socket.create_connection(target)
                threading.Thread(target=pipe, args=(c, u, record), daemon=True).start()
                threading.Thread(target=pipe, args=(u, c, None), daemon=True).start()
        threading.Thread(target=serve, daemon=True).start()

    def claude_run(url, tag):
        tmp = tempfile.mkdtemp()
        cfg = os.path.join(tmp, "mcp.json")
        json.dump({"mcpServers": {"aros": {"type": "http", "url": url}}}, open(cfg, "w"))
        env = {k: v for k, v in os.environ.items() if not k.startswith("CLAUDE_CODE") and k != "CLAUDECODE"}
        prompt = ("Call the list_volumes tool of the MCP server named aros exactly once, then reply with the volume "
                  "names it returned, one per line, and nothing else.")
        p = subprocess.run([claude, "-p", prompt, "--mcp-config", cfg, "--strict-mcp-config",
                            "--allowedTools", "mcp__aros__list_volumes", "--output-format", "stream-json", "--verbose",
                            "--max-turns", "4"], capture_output=True, text=True, timeout=300, env=env, cwd=tmp, stdin=subprocess.DEVNULL)
        open(f"{out}/claude-{tag}.jsonl", "w").write(p.stdout + "\n--- stderr\n" + p.stderr)
        msgs = []
        for line in p.stdout.splitlines():
            try: msgs.append(json.loads(line))
            except ValueError: pass
        init = next((m for m in msgs if m.get("type") == "system" and m.get("subtype") == "init"), {})
        status = {s.get("name"): s.get("status") for s in init.get("mcp_servers", [])}.get("aros")
        tools = [t for t in init.get("tools", []) if t.startswith("mcp__aros__")]
        uses = [c for m in msgs if m.get("type") == "assistant" for c in m.get("message", {}).get("content", [])
                if c.get("type") == "tool_use" and c.get("name") == "mcp__aros__list_volumes"]
        results = [c for m in msgs if m.get("type") == "user" for c in m.get("message", {}).get("content", [])
                   if isinstance(c, dict) and c.get("type") == "tool_result"]
        final = next((m.get("result", "") for m in msgs if m.get("type") == "result"), "")
        print(f"info Claude Code -> {tag}: server status {status}, tools {tools}, tool calls {len(uses)}, "
              f"result {str(final)[:120]!r}", flush=True)
        return status, tools, uses, results, p.stderr

    status, tools, uses, results, err = claude_run(f"http://{AROS}:8765/mcp", "8765")
    # The start-up status is information only: Claude Code keeps a needs-auth cache by server name
    # (~/.claude/mcp-needs-auth-cache.json, not ours to change) and then reconnects on first use.
    res_text = json.dumps(results)
    check("Claude Code (native MCP client) -> AROS dual endpoint: list_volumes called natively, the AROS volumes back",
          len(uses) >= 1 and "volumes" in res_text and "RAM Disk" in res_text and not any(r.get("is_error") for r in results),
          (status, res_text[:400]))
    status, tools, uses, results, err = claude_run(f"http://{AROS}:8766/mcp", "8766")
    check("Claude Code -> AROS modern-only endpoint: list_volumes called, the AROS volumes back",
          len(uses) >= 1 and "RAM Disk" in json.dumps(results), (status, len(uses), err[-300:]))
    # The era Claude Code chose against the dual endpoint, read from the bytes it sent (relayed as they are).
    sent = []
    relay(18999, (AROS, 8765), sent)
    status, tools, uses, results, err = claude_run("http://127.0.0.1:18999/mcp", "relayed")
    raw = b"".join(sent).decode("latin-1")
    versions = sorted(set(re.findall(r"(?im)^mcp-protocol-version:\s*(\S+)", raw)))
    methods = re.findall(r'"method"\s*:\s*"([^"]+)"', raw)
    metas = "io.modelcontextprotocol/protocolVersion" in raw
    era = "2026-07-28 (modern)" if metas and "initialize" not in methods else "2025-11-25 (legacy)" if "initialize" in methods else "?"
    open(f"{out}/claude-relayed-requests.txt", "w").write(raw)
    print(f"info Claude Code against the dual endpoint (relayed): era {era}, headers {versions}, methods {methods}", flush=True)
    check("Claude Code through a transparent relay to the AROS dual endpoint: connected, list_volumes called, its era recorded",
          len(uses) >= 1 and "RAM Disk" in json.dumps(results) and era != "?", (status, era, methods[:8]))
sys.exit(1 if fails else 0)
