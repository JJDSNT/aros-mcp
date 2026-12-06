#!/usr/bin/env python3
"""OpenCode pilot O4: the engine's own MCP client, configured at runtime, against the native AROS
endpoint over Streamable HTTP (mcpserver through mcp.library on hosted AROS, 192.168.166.2:8765).
Here the engine dials into AROS; no bridge. Run by run_direct_host.sh.

    direct_check.py BASE PASSWORD ENGINE_DIR AROS_URL AROS_OUT

For each of the engine's protocol settings (legacy, auto, 2026-07-28): add the server
(PUT /api/experimental/mcp/aros), wait until connected, call list_volumes through the model,
interrupt a slow call, check the endpoint still answers at once, disconnect, connect, remove.
The engine's log (AROS_OUT/serve.log) shows answers that came after a cancel; the endpoint's
counters (AROS_OUT/native.log) are written when it stops, after this script. PASS/FAIL and OBS lines.
"""
import asyncio
import json
import os
import sys
import time
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
BASE, PW, DIR, URL, OUT = sys.argv[1:6]
sys.argv = [sys.argv[0], BASE, PW, DIR]
from fake_llm import FakeLLM  # noqa: E402
from pilot_check import api, final_text, tool_parts  # noqa: E402

LOC = "location%5Bdirectory%5D=" + urllib.parse.quote(DIR, safe="")
results = {"pass": 0, "fail": 0}


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {detail}" if detail else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {detail}", flush=True)


async def aapi(*a):
    return await asyncio.to_thread(api, *a)


async def status(name="aros"):
    st, b = await aapi("GET", f"/api/mcp?{LOC}")
    for s in (b or {}).get("data") or []:
        if s.get("name") == name:
            return s.get("status") or {}
    return {}


async def wait_status(want, timeout=40):
    end, s = time.monotonic() + timeout, {}
    while time.monotonic() < end:
        s = await status()
        if s.get("status") == want:
            return s
        await asyncio.sleep(0.3)
    return s


async def run_call(llm, code, timeout=60, during=None):
    llm.code = code
    st, b = await aapi("POST", "/api/session", {"title": "o4", "model": {"id": "m", "providerID": "fake"}, "location": {"directory": DIR}})
    sid = b["data"]["id"]
    n0 = len(llm.requests)
    t0 = time.monotonic()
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
        await asyncio.sleep(0.2)
    return items, llm.requests[n0:], time.monotonic() - t0


def content(items):
    p = tool_parts(items or [])
    return json.dumps(p[0]["state"]) if p else ""


async def one(llm, protocol):
    tag = f"[{protocol}]"
    st, b = await aapi("PUT", f"/api/experimental/mcp/aros?{LOC}",
                       {"config": {"type": "remote", "url": URL, "oauth": False, "protocol": protocol,
                                   "timeout": {"startup": 15000}}})
    check(f"{tag} server added at runtime (PUT /api/experimental/mcp/aros)", st in (200, 204), f"{st} {b}")
    s = await wait_status("connected")
    check(f"{tag} the engine's client connected to the AROS endpoint", s.get("status") == "connected", json.dumps(s))
    if s.get("status") != "connected":
        return
    items, reqs, _ = await run_call(llm, "return await tools.aros.list_volumes({})")
    ft = final_text(items or [])
    check(f"{tag} catalog offered (the endpoint's two tools)", bool(reqs) and "aros (2 tools" in reqs[0]["system"])
    check(f"{tag} list_volumes answered from AROS", "RAM Disk" in ft, ft[:160])

    async def interrupt(sid):
        await asyncio.sleep(2)
        await aapi("POST", f"/api/session/{sid}/interrupt", {})
    items, _, secs = await run_call(llm, "return await tools.aros.test_sleep({ ms: 15000 })", during=interrupt)
    check(f"{tag} interrupt ends the slow call on the engine's side (< 8 s of 15 s)", items is not None and secs < 8, f"{secs:.1f} s")
    obs(f"{tag} what the session kept for the interrupted call", content(items)[:200])
    t0 = time.monotonic()
    items, _, _ = await run_call(llm, "return await tools.aros.list_volumes({})")
    check(f"{tag} the endpoint answers at once after the interrupt", "RAM Disk" in final_text(items or []),
          f"{time.monotonic() - t0:.1f} s")

    st, _ = await aapi("POST", f"/api/experimental/mcp/aros/disconnect?{LOC}")
    s = await wait_status("disabled", 15)
    check(f"{tag} disconnect: status leaves connected", st in (200, 204) and s.get("status") != "connected", f"{st} {json.dumps(s)}")
    st, _ = await aapi("POST", f"/api/experimental/mcp/aros/connect?{LOC}")
    s = await wait_status("connected")
    check(f"{tag} connect again: connected", s.get("status") == "connected", f"{st} {json.dumps(s)}")
    st, _ = await aapi("DELETE", f"/api/experimental/mcp/aros?{LOC}")
    s = await status()
    check(f"{tag} removed (DELETE): gone from GET /api/mcp", st in (200, 204) and not s, f"{st} {json.dumps(s)}")


async def main():
    llm = FakeLLM(18100).start()
    for protocol in ("legacy", "auto", "2026-07-28"):
        await one(llm, protocol)
    # The engine's own log: a tool answer that came after the engine had cancelled the request is
    # reported there. On legacy the AROS endpoint does not act on notifications/cancelled (ISSUE-0022).
    try:
        with open(os.path.join(OUT, "serve.log"), encoding="latin-1") as f:
            log = f.read()
        obs("answers the engine received after it had cancelled (legacy: the tool ran to its end)",
            log.count("Received a response for an unknown message ID"))
        obs("engine requests the endpoint refused with 404", log.count("(HTTP 404)"))
    except OSError:
        pass
    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed")
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
