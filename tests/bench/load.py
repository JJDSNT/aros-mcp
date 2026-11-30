#!/usr/bin/env python3
"""Fairness with one worker and load with many providers: load.py LOADSERVER"""
import http.client, json, subprocess, sys, threading, time, statistics as st
PORT = 18900
def call(method, params=None, name=None):
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=20)
    p = dict(params or {}); p["_meta"] = {"io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientInfo": {"name": "b", "version": "0"}, "io.modelcontextprotocol/clientCapabilities": {}}
    h = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream", "MCP-Protocol-Version": "2026-07-28", "Mcp-Method": method}
    if name: h["Mcp-Name"] = name; p["name"] = name; p.setdefault("arguments", {})
    t = time.monotonic()
    c.request("POST", "/mcp", json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": p}), h)
    r = c.getresponse(); b = r.read(); c.close()
    return r.status, (time.monotonic() - t) * 1000, b
def run(workers, provs, fn):
    global PORT
    PORT += 1
    s = subprocess.Popen([sys.argv[1], str(PORT), str(workers), str(provs)], stderr=subprocess.PIPE, text=True)
    line = s.stderr.readline().strip(); time.sleep(.2)
    try: fn(line)
    finally: s.terminate(); s.wait()
def pct(v): v = sorted(v); return f"median {st.median(v):7.1f}  p95 {v[int(len(v) * .95)]:7.1f}  max {v[-1]:7.1f} ms ({len(v)})"
def fair(workers, slow, ms):
    def fn(_):
        stop = time.monotonic() + 6; res = {"list": [], "deferred": [], "plain": []}; bad = []
        def loop(key, *a):
            while time.monotonic() < stop:
                s, t, b = call(*a)
                (res[key] if s == 200 else bad).append(t)
        ts = [threading.Thread(target=loop, args=("plain", "tools/call", {"arguments": {"ms": ms}}, "sleep")) for _ in range(slow)]
        ts += [threading.Thread(target=loop, args=("list", "tools/list")), threading.Thread(target=loop, args=("deferred", "tools/call", {}, "p0"))]
        for t in ts: t.start()
        for t in ts: t.join()
        print(f"workers {workers}, {slow} clients of a {ms} ms plain tool; refused {len(bad)}")
        for k, v in res.items(): print(f"   {k:9s}", pct(v) if v else "none")
    run(workers, 4, fn)
def many(n, hang):
    def fn(line):
        for i in range(hang):
            threading.Thread(target=call, args=("tools/call", {"arguments": {"hang": True}}, f"p{i + 1}"), daemon=True).start()
            if i % 4 == 3: time.sleep(5.3)          # as many as there are connections; until they time out
        if hang: time.sleep(5.5)
        l = [call("tools/list") for _ in range(100)]
        c = [call("tools/call", {}, f"p{n - 1}") for _ in range(200)]
        f = [call("tools/call", {}, "p0") for _ in range(200)]
        j = json.loads(l[0][2])
        print(f"{n} providers ({line}), {hang} hung: list {pct([x[1] for x in l])} {len(l[0][2])} bytes, tools {len(j['result']['tools']) if 'result' in j else j}, next {'nextCursor' in j.get('result', {})}")
        for k, v in (("last", c), ("first", f)): print(f"   {k:9s}", pct([x[1] for x in v]), "answered", sum(b'"isError":false' in x[2] for x in v))
    run(2, n, fn)
if "many" not in sys.argv:
    for w, s, ms in ((1, 1, 200), (1, 3, 200), (2, 3, 200), (3, 3, 200)): fair(w, s, ms)
if "fair" not in sys.argv:
    for n in (1, 8, 32, 64, 128): many(n, 0)
    many(64, 24)
