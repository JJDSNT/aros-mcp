#!/usr/bin/env python3
"""ISSUE-0024 O9: the bridge for several remote servers (ocamulti: oca_multi over mcp_hub) between the
engine v2.4.5 and several MCP servers at once, each its own attachment, checked end to end.

    run_bridge.sh OPENCODE build/oc4a/out/ocamulti build/posix_server   with CHECK=multi_check.py

Servers (posix_server): A on the runner's 18765 (open); B and C on 18766 (a token, a lab), B with the
right token, C with a wrong one; D on 18767, started later, then killed and started again.
PASS/FAIL lines, OBS for what is recorded; exit status 1 on any FAIL."""
import asyncio
import json
import os
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_llm import FakeLLM  # noqa: E402
from pilot_check import api, final_text, tool_parts  # noqa: E402  (BASE, PW, DIR from argv)

BASE, PW, DIR, BRIDGE, NATIVE = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
LLM_PORT = int(sys.argv[6]) if len(sys.argv) > 6 else 18100
SERVER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "build", "posix_server")
WORK = os.environ.get("WORK", tempfile.mkdtemp())
results = {"pass": 0, "fail": 0}
TOKEN, WRONG = "multi-right-token-0123", "multi-wrong-token-0123"


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {str(detail)[:300]}" if detail else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {str(detail)[:400]}", flush=True)


def server(port, token_file=None):
    env = dict(os.environ)
    if token_file:
        env.update(TOKEN_FILE=token_file, PLAIN_AUTH="1")
    p = subprocess.Popen([SERVER, str(port), "600000"], env=env, stdout=subprocess.DEVNULL,
                         stderr=open(os.path.join(WORK, f"server-{port}.log"), "a"))
    time.sleep(0.5)
    return p


class Multi:
    def __init__(self):
        self.cmd = os.path.join(WORK, "multi.cmd")
        open(self.cmd, "w").close()
        env = dict(os.environ, OPENCODE_PASSWORD=PW, OCA_CMD=self.cmd, OCA_MAX="5", OCA_WORKERS="2")
        self.out = open(os.path.join(WORK, "multi.out"), "w")
        self.p = subprocess.Popen([BRIDGE, BASE, DIR], env=env, stdout=subprocess.PIPE, stderr=self.out, text=True)
        self.events, self.lock = [], threading.Lock()
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            self.out.write(line)
            self.out.flush()
            try:
                e = json.loads(line)
            except ValueError:
                continue
            with self.lock:
                self.events.append(e)

    def send(self, line):
        with open(self.cmd, "a") as f:
            f.write(line + "\n")

    def evs(self, **want):
        with self.lock:
            return [e for e in self.events if all(e.get(k) == v or (k == "text" and v in (e.get("text") or "")) for k, v in want.items())]

    def wait(self, timeout, **want):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            r = self.evs(**want)
            if r:
                return r[-1]
            if self.p.poll() is not None:
                break
            time.sleep(0.1)
        return None

    def stop(self):
        self.send("quit")
        try:
            self.p.wait(20)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()
        time.sleep(0.3)
        return self.p.returncode


async def aapi(*a):
    return await asyncio.to_thread(api, *a)


async def run_call(llm, code, timeout=40):
    llm.code = code
    st, b = await aapi("POST", "/api/session", {"title": "multi", "model": {"id": "m", "providerID": "fake"},
                                                "location": {"directory": DIR}})
    sid = b["data"]["id"]
    n0 = len(llm.requests)
    await aapi("POST", f"/api/session/{sid}/prompt", {"text": "Use the remote tools."})
    end, items = time.monotonic() + timeout, None
    while time.monotonic() < end:
        st, b = await aapi("GET", f"/api/session/{sid}/message")
        its = (b or {}).get("data") or []
        if its and its[0].get("type") == "idle":
            items = its
            break
        await asyncio.sleep(0.2)
    return items, llm.requests[n0:]


def answer(items):
    parts = tool_parts(items)
    return json.dumps(parts[0]["state"]) if parts else ""


async def main():
    llm = FakeLLM(LLM_PORT).start()
    tok, wrong = os.path.join(WORK, "tok"), os.path.join(WORK, "wrong")
    open(tok, "w").write(TOKEN + "\n")
    open(wrong, "w").write(WRONG + "\n")
    sb = server(18766, tok)
    m = Multi()
    check("the bridge is up", m.wait(10, ev="up", text="yes") is not None)
    sizes = m.wait(5, ev="sizes") or {}
    obs("blocks", f"attachment {sizes.get('attachment')} bytes, hub {sizes.get('hub')} bytes")
    m.send(f"add A 127.0.0.1:{NATIVE} echo,sleep")
    m.send(f"add B 127.0.0.1:18766 * token={tok} lab")
    m.send(f"add C 127.0.0.1:18766 * token={wrong} lab")
    m.send("add D 127.0.0.1:18767 echo")
    m.send(f"add P 127.0.0.1:18766 * token={tok}")
    check("A attached", m.wait(20, ev="att", att="A", state="attached") is not None)
    check("B attached (its own token)", m.wait(20, ev="att", att="B", state="attached") is not None)
    c = m.wait(20, ev="att", att="C", text="401")
    check("C not attached: its server refused its token (401), not retried", c is not None, c)
    d = m.wait(20, ev="att", att="D", state="waiting for its server")
    check("D waiting: its server unreachable", d is not None and "unreachable" in (d.get("text") or ""), d)
    p = m.wait(10, ev="att", att="P")
    check("P refused: a token without TLS outside a lab", p is not None and "only in a lab" in (p.get("text") or ""), p)
    obs("B's catalog notes", [e.get("text") for e in m.evs(ev="note", att="B")][:3])
    time.sleep(3)
    check("C not retried (one listing)", len(m.evs(ev="server", att="C", text="401")) == 1,
          [e.get("text") for e in m.evs(ev="server", att="C")])

    items, reqs = await run_call(llm, "return await tools.A.echo({n: 1})")
    sysp = reqs[0]["system"] if reqs else ""
    check("the engine offers A and B to the model, each under its name", "A (2 tools" in sysp and "B (" in sysp,
          [l for l in sysp.splitlines() if "tools" in l][:6])
    check("neither C nor D offered", "C (" not in sysp and "D (" not in sysp)
    check("a call through A answered", '"isError": false' in answer(items) or "isError\": false" in answer(items) or
          bool(m.evs(ev="end", att="A", outcome="ok")), answer(items)[:200])
    items, reqs = await run_call(llm, "return await tools.B.echo({n: 2})")
    e = m.evs(ev="end", att="B")
    check("a call through B answered (its token sent by the hub)", bool(e) and e[-1]["outcome"] == "ok" and e[-1]["delivered"] == 1, e[-1:])

    # recovery: D's server appears
    sd = server(18767)
    check("D attached once its server came", m.wait(20, ev="att", att="D", state="attached") is not None)
    items, reqs = await run_call(llm, "return await tools.D.echo({n: 3})")
    e = m.evs(ev="end", att="D")
    check("a call through D answered", bool(e) and e[-1]["outcome"] == "ok", e[-1:])
    # D's server dies: the next call finds it gone; D detaches alone, A and B stay attached
    sd.kill()
    sd.wait()
    n_att = len(m.evs(ev="att", att="A", state="attached")) + len(m.evs(ev="att", att="B", state="attached"))
    items, reqs = await run_call(llm, "return await tools.D.echo({n: 4})")
    e = m.evs(ev="end", att="D")
    check("D's call: connect, effect none", bool(e) and e[-1]["outcome"] == "connect" and e[-1]["effect"] == "none", e[-1:])
    check("D detached: waiting for its server", m.wait(10, ev="att", att="D", text="unreachable") is not None)
    check("A and B not disturbed", n_att == len(m.evs(ev="att", att="A", state="attached")) + len(m.evs(ev="att", att="B", state="attached")))
    n_d = len(m.evs(ev="att", att="D", state="attached"))
    sd = server(18767)
    end = time.monotonic() + 25
    while time.monotonic() < end and len(m.evs(ev="att", att="D", state="attached")) < n_d + 1:
        time.sleep(0.2)
    check("D attached again (a new catalog generation)", len(m.evs(ev="att", att="D", state="attached")) == n_d + 1,
          len(m.evs(ev="att", att="D", state="attached")))
    items, reqs = await run_call(llm, "return await tools.D.echo({n: 5})")
    e = m.evs(ev="end", att="D")
    check("a call through D answered again", bool(e) and e[-1]["outcome"] == "ok", e[-1:])

    # remove B: gone from the engine; the others stay
    m.send("remove B")
    check("B removed", m.wait(10, ev="removed", att="B") is not None)
    items, reqs = await run_call(llm, "return await tools.A.echo({n: 6})")
    sysp = reqs[0]["system"] if reqs else ""
    check("after the removal: A and D offered, B not", "A (" in sysp and "D (" in sysp and "B (" not in sysp,
          [l for l in sysp.splitlines() if "tools" in l][:6])

    rc = m.stop()
    check("the bridge ended cleanly", rc == 0, rc)
    by = m.evs(ev="bytes")
    check("every attachment's block given back", bool(by) and by[-1].get("attachments") == 0, by)
    with open(os.path.join(WORK, "multi.out")) as f:
        out = f.read()
    logs = "".join(open(os.path.join(WORK, n)).read() for n in os.listdir(WORK) if n.startswith("server-"))
    check("no token and no password in the bridge's output", TOKEN not in out and WRONG not in out and PW not in out)
    check("no token in the servers' logs", TOKEN not in logs and WRONG not in logs)
    for s in (sb, sd):
        s.kill()
        s.wait()
    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed", flush=True)
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
