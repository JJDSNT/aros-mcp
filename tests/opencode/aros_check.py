#!/usr/bin/env python3
"""OpenCode pilot O3 on hosted AROS: the engine (here, on the host) calls native AROS tools through
mcpattach (Zune window, mcp.library). Run by run_aros_host.sh.

    aros_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Reads mcpattach's event log (AROS_OUT/attach.log, written live), sends the window's commands
through AROS_OUT/attach.cmd, takes a screenshot of the Xvfb display during a slow call
(AROS_OUT/ui-during-call.png, when ImageMagick's `import` is present). PASS/FAIL and OBS lines.
"""
import asyncio
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
BASE, PW, DIR, OUT = sys.argv[1:5]
sys.argv = [sys.argv[0], BASE, PW, DIR]            # pilot_check reads these at import
from fake_llm import FakeLLM  # noqa: E402
from pilot_check import api, final_text, tool_parts  # noqa: E402

LOG, CMD, NAME = os.path.join(OUT, "attach.log"), os.path.join(OUT, "attach.cmd"), "arosbox"
results = {"pass": 0, "fail": 0}


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {detail}" if detail else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {detail}", flush=True)


def evs(**kw):
    out = []
    try:
        with open(LOG, encoding="latin-1") as f:
            for line in f:
                try:
                    e = json.loads(line)
                except ValueError:
                    continue
                if all(e.get(k) == v for k, v in kw.items()):
                    out.append(e)
    except FileNotFoundError:
        pass
    return out


def wait(timeout, **kw):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if evs(**kw):
            return evs(**kw)[-1]
        time.sleep(0.2)
    return None


def command(text):
    with open(CMD + ".tmp", "w") as f:
        f.write(text + "\n")
    os.rename(CMD + ".tmp", CMD)


def screenshot(path):
    try:
        disp, auth = None, None
        for line in subprocess.run(["ps", "-C", "Xvfb", "-o", "args="], capture_output=True, text=True).stdout.splitlines():
            toks = line.split()
            for i, tok in enumerate(toks):
                if tok.startswith(":") and tok[1:].isdigit():
                    disp = tok
                if tok == "-auth" and i + 1 < len(toks):
                    auth = toks[i + 1]                  # xvfb-run's own cookie file
        env = dict(os.environ, XAUTHORITY=auth) if auth else None
        if disp and subprocess.run(["import", "-display", disp, "-window", "root", path], capture_output=True, timeout=20,
                                   env=env).returncode == 0:
            return disp
    except (OSError, subprocess.TimeoutExpired):
        pass
    return None


async def aapi(*a):
    return await asyncio.to_thread(api, *a)


async def run_call(llm, code, timeout=60, during=None):
    llm.code = code
    st, b = await aapi("POST", "/api/session", {"title": "aros", "model": {"id": "m", "providerID": "fake"}, "location": {"directory": DIR}})
    sid = b["data"]["id"]
    n0 = len(llm.requests)
    await aapi("POST", f"/api/session/{sid}/prompt", {"text": "Use the AROS tool."})
    if during:
        await during(sid)
    end, items = time.monotonic() + timeout, None
    while time.monotonic() < end:
        st, b = await aapi("GET", f"/api/session/{sid}/message")
        its = (b or {}).get("data") or []
        if its and its[0].get("type") == "idle":
            items = its
            break
        await asyncio.sleep(0.3)
    return sid, items, llm.requests[n0:]


def content(items):
    p = tool_parts(items)
    return json.dumps(p[0]["state"]) if p else ""


async def main():
    llm = FakeLLM(18100).start()
    T = f"tools.{NAME}"
    a = wait(90, ev="state", text="attached")
    check("mcpattach on AROS attached to the engine (outbound WebSocket, Basic)", a is not None,
          "; ".join(e.get("text", "") for e in evs(ev="state"))[-300:])
    if not a:
        print(f"{results['pass']} passed, {results['fail']} failed")
        return 1
    obs("before the engine was up", f"{len([e for e in evs(ev='state') if 'not attached' in (e.get('text') or '')])} refused attempts, then attached")

    sid, items, reqs = await run_call(llm, f"return await {T}.list_volumes({{}})")
    ft = final_text(items)
    check("catalog offered to the model (2 selected AROS tools)", bool(reqs) and f"{NAME} (2 tools" in reqs[0]["system"])
    check("the engine called a native AROS tool through mcp.library: AROS volumes in the session", "RAM Disk" in ft, ft[:160])
    e = evs(ev="end")[-1] if evs(ev="end") else {}
    check("recorded on AROS: answered, effect done", e.get("outcome") == "ok" and e.get("effect") == "done" and e.get("delivered") == 1, json.dumps(e))

    async def interrupt(sid):
        await asyncio.sleep(2)
        disp = screenshot(os.path.join(OUT, "ui-during-call.png"))
        obs("screenshot during a running call", f"{OUT}/ui-during-call.png from {disp}" if disp else "not taken")
        await aapi("POST", f"/api/session/{sid}/interrupt", {})
    n = len(evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.test_sleep({{ ms: 10000 }})", during=interrupt)
    wait(15, ev="end", text="cancelled by the engine")
    ends = evs(ev="end")[n:]
    e = ends[-1] if ends else {}
    check("engine interrupt: the native call cancelled through McpCallCancel, no answer sent",
          e.get("outcome") == "cancelled" and e.get("delivered") == 0 and e.get("text") == "cancelled by the engine", json.dumps(e))
    check("the native call stopped early (< 6 s of 10 s)", e.get("ms", 99999) < 6000, str(e.get("ms")))
    obs("effect after the engine's cancel", e.get("effect"))

    async def cancel_local(sid):
        await asyncio.sleep(2)
        command("cancelsel")                    # what the button does: the selected (newest) call
    n = len(evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.test_sleep({{ ms: 10000 }})", during=cancel_local)
    ends = evs(ev="end")[n:]
    e = ends[-1] if ends else {}
    check("cancel from the window: the engine is told, effect unknown, not retried",
          e.get("outcome") == "cancelled" and e.get("effect") == "unknown" and e.get("delivered") == 1 and
          "effect is unknown" in content(items) and "cancelled on AROS" in content(items), content(items)[:200])

    async def drop(sid):
        await asyncio.sleep(2)
        command("drop")
    n, ncall = len(evs(ev="end")), len(evs(ev="call"))
    gen0 = evs(ev="state", text="attached")[-1]["gen"]
    sid, items, _ = await run_call(llm, f"return await {T}.test_sleep({{ ms: 10000 }})", during=drop)
    a2 = wait(30, ev="state", text="attached", gen=gen0 + 1)
    ends = evs(ev="end")[n:]
    e = ends[-1] if ends else {}
    check("a call lost with its connection: undeliverable, effect unknown, recorded on AROS",
          e.get("delivered") == 0 and e.get("effect") == "unknown" and "undeliverable" in (e.get("text") or ""), json.dumps(e))
    check("reconnected (new generation, attached)", a2 is not None)
    time.sleep(4)
    check("no replay: the lost call was submitted once", len(evs(ev="call")) == ncall + 1, str(len(evs(ev="call")) - ncall))
    sid, items, _ = await run_call(llm, f"return await {T}.list_volumes({{}})")
    check("calls work on the new connection", "RAM Disk" in final_text(items))

    command("quit")
    fin = wait(30, ev="ui", final=1)
    check("quit from the window's command: the bridge stopped, the window closed", fin is not None and evs(ev="state", text="stopped") != [],
          json.dumps(fin))
    gaps = [x["max_gap_ms"] for x in evs(ev="ui")]
    check("the window never blocked: longest gap between its 100 ms ticks < 500 ms", bool(gaps) and max(gaps) < 500,
          f"max {max(gaps) if gaps else '-'} ms over {fin.get('ticks') if fin else '?'} ticks")
    obs("bridge counters on AROS", json.dumps(fin))
    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed")
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
