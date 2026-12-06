#!/usr/bin/env python3
"""era_check.py SERVER - ISSUE-0021 D1: our server (posix_server) against reference clients of
both eras over Streamable HTTP. The Python SDK `mcp` 2.3.0 (dual-era) in its three connect modes,
and the TypeScript SDK (legacy only), each validating every answer with its own schemas. Run with
the test virtual environment's Python (build/era-venv), node_modules in build/era-node.
Two server configurations: dual-era (default) and modern-only (NOLEGACY), each against a table
of expected outcomes; a mode that passes where it should fail fails the run too."""
import asyncio, json, os, socket, subprocess, sys, time
from mcp import Client

server = sys.argv[1]
here = os.path.dirname(os.path.abspath(__file__))
node_dir = os.environ.get("ERA_NODE", os.path.join(here, "..", "..", "build", "era-node"))
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f": {str(info)[:300]}" if info else ""), flush=True)
    fails += not ok

# configuration -> mode -> (expected outcome, protocol version reported)
EXPECTED = {
    "dual":   {"legacy": ("pass", "2025-11-25"), "auto": ("pass", "2026-07-28"), "2026-07-28": ("pass", "2026-07-28"), "ts": ("pass", "2025-11-25")},
    "modern": {"legacy": ("fail", None), "auto": ("pass", "2026-07-28"), "2026-07-28": ("pass", "2026-07-28"), "ts": ("fail", None)},
}

def start(port, env):
    p = subprocess.Popen([server, str(port), "3000"], env=dict(os.environ, **env), stderr=subprocess.PIPE, text=True)
    for _ in range(100):
        try: socket.create_connection(("127.0.0.1", port), 0.2).close(); return p
        except OSError: time.sleep(0.05)
    raise SystemExit("server did not start")

async def py_mode(url, mode):
    async with Client(url, mode=mode, read_timeout_seconds=10) as client:
        names = [t.name for t in (await client.list_tools()).tools]
        r = await client.call_tool("list_volumes", {})
        bad = await client.call_tool("list_volumes", {"x": 1})
        deferred = await client.call_tool("p_echo", {"k": 1})      # answered later by a provider
        text = "".join(c.text for c in r.content if getattr(c, "type", "") == "text")
        return {"version": client.protocol_version, "tools": names, "isError": r.is_error, "text": text,
                "structured": r.structured_content, "bad": bad.is_error,
                "deferred": deferred.structured_content}

def run_py(url, mode):
    try: return asyncio.run(asyncio.wait_for(py_mode(url, mode), 20)), None
    except BaseException as e: return None, f"{type(e).__name__}: {e}"[:300]

def run_ts(url):
    # ESM resolves packages from the script's own directory: run a copy beside node_modules
    import shutil
    shutil.copy(os.path.join(here, "era_ts_client.mjs"), os.path.join(node_dir, "era_ts_client.mjs"))
    p = subprocess.run(["node", "era_ts_client.mjs", url], capture_output=True, text=True, timeout=60, cwd=node_dir)
    try: out = json.loads(p.stdout.strip().splitlines()[-1])
    except Exception: return None, (p.stdout + p.stderr)[-300:]
    if not out.get("ok"): return None, out.get("error")
    c = out.get("call") or {}
    return {"version": out.get("version"), "tools": out.get("tools", []), "isError": c.get("isError"), "text": c.get("text"),
            "structured": c.get("structured"), "bad": out.get("bad"), "session": out.get("session"),
            "deferred": out.get("deferred")}, None

port = 18930
for conf, env in (("dual", {}), ("modern", {"NOLEGACY": "1"})):
    srv = start(port, env)
    url = f"http://127.0.0.1:{port}/mcp"
    for mode in ("legacy", "auto", "2026-07-28", "ts"):
        want, wver = EXPECTED[conf][mode]
        res, err = run_ts(url) if mode == "ts" else run_py(url, mode)
        if want == "pass":
            ok = (res is not None and res.get("version") == wver and "list_volumes" in res.get("tools", [])
                  and not res.get("isError") and "volumes" in (res.get("text") or "") and res.get("bad") is True
                  and res.get("deferred") == {"k": 1})
            if res: res = {k: v for k, v in res.items() if k != "tools"} | {"ntools": len(res.get("tools", []))}
            check(f"[{conf}] {'TypeScript SDK client (legacy)' if mode == 'ts' else 'Python SDK client, mode ' + mode}: "
                  f"tools/list and tools/call, version {wver}", ok, res if res else err)
            if mode in ("legacy", "ts") and res:
                check(f"[{conf}]   no session minted to the {'TypeScript' if mode == 'ts' else 'Python'} client", not res.get("session"), res.get("session"))
        else:
            check(f"[{conf}] {'TypeScript SDK client (legacy)' if mode == 'ts' else 'Python SDK client, mode ' + mode}: refused, as expected",
                  res is None, err if res is None else res)
    srv.terminate()
    try: _, e = srv.communicate(timeout=10)
    except subprocess.TimeoutExpired: srv.kill(); _, e = srv.communicate()
    check(f"[{conf}] server exits clean (sanitizers)", "ERROR" not in (e or "") and "runtime error" not in (e or ""), (e or "")[-300:])
    port += 1
print(f"{fails} failures"); sys.exit(fails != 0)
