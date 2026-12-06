#!/usr/bin/env python3
"""OpenCode pilot O4: the engine's own MCP client, configured at runtime, against the native AROS
endpoint over Streamable HTTP (mcpserver through mcp.library on hosted AROS, 192.168.166.2:8765).
Here the engine dials into AROS; no bridge. Run by run_direct_host.sh.

    direct_check.py BASE PASSWORD ENGINE_DIR AROS_URL AROS_OUT

For each of the engine's protocol settings (legacy, auto, 2026-07-28), each on its own dual-era
endpoint (8765, 8767, 8768): add the server
(PUT /api/experimental/mcp/aros), wait until connected, call list_volumes through the model,
interrupt a slow call, check the endpoint still answers at once, disconnect, connect, remove.
Then the era auto picks, without a silent fallback: a second endpoint on port 8766 is modern only
(NOLEGACY) and has the production catalog (list_volumes, no test tool). auto must connect and get an
answer from it, which only the modern era can; legacy, the control, must not connect.
Last, the endpoints' own era counters (MCPE_MODERN, MCPE_LEGACY, MCPE_VERSION_REFUSED, printed by
mcpserver when it stops): this script writes host-done, AROS stops them, and the counters show what
each setting negotiated on the server's side.
The engine's log (AROS_OUT/serve.log) shows answers that came after a cancel; the endpoint's
counters (AROS_OUT/native.log) are written when it stops, after this script. PASS/FAIL and OBS lines.
"""
import asyncio
import json
import os
import re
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


URL_MODERN = URL.replace(":8765/", ":8766/")
URLS = {"legacy": URL, "auto": URL.replace(":8765/", ":8767/"), "2026-07-28": URL.replace(":8765/", ":8768/")}
LOGS = {"legacy": "native.log", "auto": "auto.log", "2026-07-28": "m2026.log", "nolegacy": "modern.log"}


def eras(name):
    try:
        with open(os.path.join(OUT, LOGS[name]), encoding="latin-1") as f:
            m = re.search(r"eras: modern (\d+) legacy (\d+) version-refused (\d+)", f.read())
    except OSError:
        return None
    return dict(zip(("modern", "legacy", "version"), map(int, m.groups()))) if m else None


async def status(name="aros"):
    st, b = await aapi("GET", f"/api/mcp?{LOC}")
    for s in (b or {}).get("data") or []:
        if s.get("name") == name:
            return s.get("status") or {}
    return {}


async def wait_status(want, timeout=40, name="aros"):
    end, s = time.monotonic() + timeout, {}
    while time.monotonic() < end:
        s = await status(name)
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
                       {"config": {"type": "remote", "url": URLS[protocol], "oauth": False, "protocol": protocol,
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
    secs = time.monotonic() - t0
    check(f"{tag} the endpoint answers again after the interrupt", "RAM Disk" in final_text(items or []), f"{secs:.1f} s")
    obs(f"{tag} the next call waited", f"{secs:.1f} s" + (" (legacy: the cancelled call ran to its end, ISSUE-0022)" if protocol == "legacy" else ""))

    st, _ = await aapi("POST", f"/api/experimental/mcp/aros/disconnect?{LOC}")
    s = await wait_status("disabled", 15)
    check(f"{tag} disconnect: status leaves connected", st in (200, 204) and s.get("status") != "connected", f"{st} {json.dumps(s)}")
    st, _ = await aapi("POST", f"/api/experimental/mcp/aros/connect?{LOC}")
    s = await wait_status("connected")
    check(f"{tag} connect again: connected", s.get("status") == "connected", f"{st} {json.dumps(s)}")
    st, _ = await aapi("DELETE", f"/api/experimental/mcp/aros?{LOC}")
    s = await status()
    check(f"{tag} removed (DELETE): gone from GET /api/mcp", st in (200, 204) and not s, f"{st} {json.dumps(s)}")


def around(reqs, word):
    t = reqs[0]["system"] if reqs else ""
    i = t.find(word)
    return t[max(0, i - 40):i + 160] if i >= 0 else "(not in the system prompt)"


async def strict(llm):
    """auto against a modern-only endpoint: connected and answering means it chose modern."""
    loc = f"/api/experimental/mcp/arosmodern?{LOC}"
    for protocol, should in (("auto", True), ("legacy", False)):
        tag = f"[{protocol} vs NOLEGACY]"
        st, b = await aapi("PUT", loc, {"config": {"type": "remote", "url": URL_MODERN, "oauth": False, "protocol": protocol,
                                                   "timeout": {"startup": 15000}}})
        s = await wait_status("connected", 25, "arosmodern")
        ok = s.get("status") == "connected"
        if should:
            check(f"{tag} auto connects to a modern-only endpoint (no legacy fallback possible)", ok, json.dumps(s))
            items, reqs, _ = await run_call(llm, "return await tools.arosmodern.list_volumes({})")
            ft = final_text(items or [])
            check(f"{tag} answered by the modern era", "RAM Disk" in ft, ft[:160])
            check(f"{tag} production catalog: one tool, no test_sleep", bool(reqs) and re.search(r"arosmodern \(1 tools?\b", reqs[0]["system"]) is not None
                  and "test_sleep" not in reqs[0]["system"], around(reqs, "arosmodern"))
        else:
            check(f"{tag} control: legacy does not connect to it", not ok, json.dumps(s))
        st, _ = await aapi("DELETE", loc)
        check(f"{tag} removed", st in (200, 204), str(st))


async def main():
    llm = FakeLLM(18100).start()
    for protocol in ("legacy", "auto", "2026-07-28"):
        await one(llm, protocol)
    await strict(llm)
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
    # the endpoints' counters: ask AROS to stop them (host-done), wait until they printed
    open(os.path.join(OUT, "host-done"), "w").close()
    end, got = time.monotonic() + 60, {}
    while time.monotonic() < end and len(got) < 4:
        got = {k: v for k in LOGS if (v := eras(k)) is not None}
        await asyncio.sleep(0.5)
    obs("endpoint era counters", json.dumps(got))
    lg, au, md, nl = (got.get(k) or {} for k in ("legacy", "auto", "2026-07-28", "nolegacy"))
    check("[legacy] the endpoint served the legacy era only", lg.get("legacy", 0) > 0 and lg.get("modern") == 0 and lg.get("version") == 0, lg)
    check("[auto] on a dual-era endpoint, where legacy was possible, auto negotiated modern: no legacy request at all",
          au.get("modern", 0) > 0 and au.get("legacy") == 0 and au.get("version") == 0, au)
    check("[2026-07-28] the endpoint served the modern era only", md.get("modern", 0) > 0 and md.get("legacy") == 0 and md.get("version") == 0, md)
    check("[NOLEGACY] auto served modern; the legacy control refused for its version, never served",
          nl.get("modern", 0) > 0 and nl.get("legacy") == 0 and nl.get("version", 0) >= 1, nl)
    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed")
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
