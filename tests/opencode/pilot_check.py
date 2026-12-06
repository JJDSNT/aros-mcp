#!/usr/bin/env python3
"""OpenCode pilot, step 2: the client-MCP attachment checked against a running engine.

    pilot_check.py BASE PASSWORD DIR [LLM_PORT]

BASE is the engine (`opencode serve`, v2.4.5) with OPENCODE_SERVER_PASSWORD=PASSWORD, whose working
directory DIR holds an opencode.json naming the provider `fake` at 127.0.0.1:LLM_PORT (default
18100) as the model `fake/m`; this script serves that provider itself (fake_llm.FakeLLM) and opens
the attachments itself (attach_responder.Responder). Prints PASS/FAIL lines for the contract and
OBS lines for behaviour recorded, not asserted; exit status 1 on any FAIL.
"""
import asyncio
import base64
import json
import os
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from attach_responder import Responder  # noqa: E402
from fake_llm import FakeLLM  # noqa: E402

BASE, PW, DIR = sys.argv[1], sys.argv[2], sys.argv[3]
LLM_PORT = int(sys.argv[4]) if len(sys.argv) > 4 and sys.argv[4].isdigit() else 18100   # also imported by bridge_check.py
results = {"pass": 0, "fail": 0}
CALL = 'return await tools.arostest.fixed_volumes({ tag: "pilot" })'


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {detail}" if detail else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {detail}", flush=True)


def api(method, path, body=None):
    h = {"authorization": "Basic " + base64.b64encode(f"opencode:{PW}".encode()).decode(),
         "content-type": "application/json"}
    req = urllib.request.Request(BASE + path, method=method, headers=h,
                                 data=None if body is None else json.dumps(body).encode())
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            raw = r.read()
            return r.status, (json.loads(raw) if raw else None)
    except urllib.error.HTTPError as e:
        raw = e.read()
        try:
            return e.code, json.loads(raw)
        except ValueError:
            return e.code, raw.decode(errors="replace")


async def aapi(*a):
    return await asyncio.to_thread(api, *a)


async def session():
    st, b = await aapi("POST", "/api/session", {"title": "pilot", "model": {"id": "m", "providerID": "fake"},
                                                "location": {"directory": DIR}})
    return b["data"]["id"]


async def prompt(sid, text="Use the AROS tool."):
    return await aapi("POST", f"/api/session/{sid}/prompt", {"text": text})


async def wait_idle(sid, timeout=30):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        st, b = await aapi("GET", f"/api/session/{sid}/message")
        items = (b or {}).get("data") or []
        if items and items[0].get("type") == "idle":
            return items
        await asyncio.sleep(0.2)
    return None


def tool_parts(items):
    return [c for it in items or [] if it.get("type") == "assistant" for c in it.get("content") or [] if c.get("type") == "tool"]


def final_text(items):
    for it in items or []:
        if it.get("type") == "assistant":
            t = "".join(c.get("text", "") for c in it.get("content") or [] if c.get("type") == "text")
            if t:
                return t
    return ""


def R(**o):
    o.setdefault("base", BASE)
    o.setdefault("name", "arostest")
    o.setdefault("dir", DIR)
    o.setdefault("password", PW)
    return Responder(**o)


async def run_call(llm, code=CALL, timeout=30, before=None):
    llm.code = code
    sid = await session()
    n0 = len(llm.requests)
    await prompt(sid)
    if before:
        await before(sid)
    items = await wait_idle(sid, timeout)
    return sid, items, llm.requests[n0:]


async def main():
    llm = FakeLLM(LLM_PORT).start()
    st, info = await aapi("GET", "/api/info")
    obs("engine", f"/api/info {st} version {(info or {}).get('version')}")

    # 1. Handshake, catalog, one call end to end.
    r = R(label="A")
    check("upgrade with Basic credentials", await r.open())
    check("attach completes (initialize, initialized, tools/list)", await r.wait_attached())
    ini = r.methods_in("initialize")
    p = (ini[0].get("params") if ini else {}) or {}
    check("initialize offers 2025-11-25", p.get("protocolVersion") == "2025-11-25", str(p.get("protocolVersion")))
    check("no server/discover probe", not r.methods_in("server/discover"))
    obs("initialize capabilities", json.dumps(p.get("capabilities")) + " clientInfo " + json.dumps(p.get("clientInfo")))
    order = [m.get("method") for _, d, m in r.frames if d == "in" and isinstance(m, dict)]
    check("order initialize, notifications/initialized, tools/list",
          order[:3] == ["initialize", "notifications/initialized", "tools/list"], str(order[:3]))
    sid, items, reqs = await run_call(llm)
    calls = r.methods_in("tools/call")
    check("catalog offered to the model (Code Mode)", bool(reqs) and "arostest (2 tools" in reqs[0]["system"],
          "execute offered" if reqs and "execute" in reqs[0]["tools"] else "no execute")
    check("exactly one tools/call reached the responder", len(calls) == 1, str(len(calls)))
    meta = ((calls[0].get("params") or {}).get("_meta") or {}) if calls else {}
    check("_meta ai.opencode/sessionID is the session", meta.get("ai.opencode/sessionID") == sid, str(meta))
    check("_meta carries a progressToken", "progressToken" in meta)
    check("arguments passed through", calls and calls[0]["params"].get("arguments") == {"tag": "pilot"})
    check("result reaches the session", "RAM Disk" in final_text(items), final_text(items)[:80])
    check("no list in GET /api/mcp shows the attachment",
          "arostest" not in json.dumps((await aapi("GET", "/api/mcp"))[1]))

    # 2. isError and a JSON-RPC error.
    sid, items, _ = await run_call(llm, 'return await tools.arostest.error_tool({})')
    parts = tool_parts(items)
    st = parts[0]["state"] if parts else {}
    check("isError result reaches the session as a failure", "failed on purpose" in json.dumps(st), json.dumps(st)[:200])
    obs("isError as seen by the model", json.dumps(st)[:240])

    # 3. A malformed frame keeps the connection.
    await r.send_raw("this is not json")
    await asyncio.sleep(1)
    n = len(r.methods_in("tools/call"))
    sid, items, _ = await run_call(llm)
    check("connection survives a malformed frame", not r.closed.is_set() and len(r.methods_in("tools/call")) == n + 1)

    # 4. list_changed: the engine lists again and the new tool is callable.
    lists = len(r.methods_in("tools/list"))
    await r.list_changed()
    await asyncio.sleep(1.5)
    check("notifications/tools/list_changed makes the engine list again", len(r.methods_in("tools/list")) == lists + 1)
    sid, items, reqs = await run_call(llm, 'return await tools.arostest.late_tool({})')
    check("tool added by list_changed is callable", "late" in final_text(items), final_text(items)[:60])
    check("catalog grows to 3 tools", bool(reqs) and "arostest (3 tools" in reqs[0]["system"])

    # 5. Stacking under one name: the most recent serves; closing it falls back to the earlier one.
    b = R(label="B")
    await b.open()
    await b.wait_attached()
    na = len(r.methods_in("tools/call"))
    sid, items, _ = await run_call(llm)
    check("most recent attachment of a name serves the call", "[B]" in final_text(items) and len(r.methods_in("tools/call")) == na,
          final_text(items)[:60])
    la = len(r.methods_in("tools/list"))
    await b.close()
    await asyncio.sleep(1.5)
    check("closing the top attachment relists the one below", len(r.methods_in("tools/list")) == la + 1)
    sid, items, _ = await run_call(llm)
    check("the earlier attachment serves again", "[A]" in final_text(items), final_text(items)[:60])

    # 6. Two names in one location.
    c = R(name="arostest2", label="C")
    await c.open()
    await c.wait_attached()
    sid, items, reqs = await run_call(llm, 'return await tools.arostest2.fixed_volumes({ tag: "pilot" })')
    check("two names coexist in one location", bool(reqs) and "arostest2 (2 tools" in reqs[0]["system"] and "[C]" in final_text(items))
    await c.close()

    # 7. ping during a slow call; interrupt during a slow call.
    r.o["slow_ms"] = 6000
    pings = len(r.methods_in("ping"))
    sid, items, _ = await run_call(llm, timeout=40)
    obs("ping during a 6 s call", f"{len(r.methods_in('ping')) - pings} ping(s) from the engine")
    check("slow call (6 s) completes", "RAM Disk" in final_text(items))
    r.o["slow_ms"] = 8000
    cancels = len(r.methods_in("notifications/cancelled"))

    async def interrupt(sid):
        await asyncio.sleep(2)
        st, body = await aapi("POST", f"/api/session/{sid}/interrupt", {})
        obs("interrupt", f"HTTP {st}")
    sid, items, _ = await run_call(llm, timeout=40, before=interrupt)
    await asyncio.sleep(7)
    got = r.methods_in("notifications/cancelled")[cancels:]
    obs("notifications/cancelled after interrupt", json.dumps(got)[:200] if got else "none received")
    obs("session after interrupt", json.dumps(tool_parts(items)[0]["state"])[:200] if tool_parts(items) else str(items and items[0]))
    r.o["slow_ms"] = 0

    # 8. Removal on disconnect.
    await r.close()
    await asyncio.sleep(1)
    sid, items, reqs = await run_call(llm)
    check("catalog removed after the socket closes", bool(reqs) and "arostest (" not in reqs[0]["system"])
    obs("call after removal", (final_text(items) or json.dumps(tool_parts(items)[:1]))[:200])

    # 9. Connection lost during a call: one delivery, no replay on reconnect.
    d = R(close_on_call=True)
    await d.open()
    await d.wait_attached()
    sid, items, _ = await run_call(llm, timeout=40)
    check("lost connection: the call was delivered once", len(d.methods_in("tools/call")) == 1)
    obs("session after the connection was lost mid-call", (json.dumps(tool_parts(items)[0]["state"]) if tool_parts(items) else str(items and items[0]))[:240])
    e = R(label="E")
    await e.open()
    await e.wait_attached()
    await asyncio.sleep(4)
    check("no replay to the reconnected attachment", not e.methods_in("tools/call"))
    await e.close()

    # 10. Authentication and origin.
    for label, o, want in [
        ("no credentials: 401", {"auth": "none"}, 401),
        ("wrong password: 401", {"password": "wrong"}, 401),
        ("auth_token query: accepted", {"auth": "token"}, None),
        ("Origin of another host: 403", {"origin": "http://evil.example"}, 403),
        ("Origin of the same host: accepted", {"origin": BASE}, None),
    ]:
        x = R(**o)
        ok = await x.open()
        check(label, (not ok and x.status == want) if want else (ok and await x.wait_attached()), str(x.status))
        await x.close()
    t = R(auth="ticket")
    ok = await t.open()
    check("ticket: accepted", ok and await t.wait_attached())
    obs("ticket answer", json.dumps(t.frames[0][2])[:160])
    await t.close()
    t2 = R(auth="ticket", ticket=t.used_ticket)
    check("ticket reused: 403", not await t2.open() and t2.status == 403, str(t2.status))
    body, tk = R().mint_ticket()
    t3 = R(name="othername", auth="ticket", ticket=tk)
    check("ticket for another name: 403", not await t3.open() and t3.status == 403, str(t3.status))

    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed")
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
