#!/usr/bin/env python3
"""OpenCode pilot O3: the bridge (ocabridge, the host build of examples/opencode4aros/server) between the engine
v2.4.5 and a native MCP endpoint (posix_server here, mcpserver on AROS), checked end to end.

    bridge_check.py BASE PASSWORD DIR BRIDGE NATIVE_PORT [LLM_PORT]

The engine runs as for pilot_check.py (opencode.json in DIR naming the provider `fake`); this script
serves that provider (fake_llm.FakeLLM), starts BRIDGE and reads its JSON events. PASS/FAIL lines
for the contract, OBS for what is recorded; exit status 1 on any FAIL.
"""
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
NATIVE_LOG = os.environ.get("NATIVE_LOG", "")      # the native test server's stderr, written live


def native_starts():
    """Sleeps the native server started: what reached it, whatever the bridge says."""
    try:
        with open(NATIVE_LOG) as f:
            return sum(1 for line in f if line.startswith("sleep start "))
    except OSError:
        return -1
NAME = "arosnative"
results = {"pass": 0, "fail": 0}


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {detail}" if detail else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {detail}", flush=True)


class Bridge:
    def __init__(self, native_port=NATIVE, tools="list_volumes,echo,fail,sleep,bad", extra_env=None):
        self.cmd = os.path.join(tempfile.mkdtemp(prefix="oca"), "cmd")
        env = dict(os.environ, OPENCODE_PASSWORD=PW, OCA_CMD=self.cmd, OCA_TIMEOUT_MS="30000")
        env.update(extra_env or {})
        self.events = []
        self.lock = threading.Lock()
        self.p = subprocess.Popen([BRIDGE, BASE, NAME, f"127.0.0.1:{native_port}", tools, DIR],
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, text=True)
        self.t = threading.Thread(target=self.read, daemon=True)
        self.t.start()
        self.err = []
        threading.Thread(target=lambda: self.err.extend(self.p.stderr), daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            try:
                e = json.loads(line)
            except ValueError:
                e = {"ev": "raw", "text": line.strip()}
            with self.lock:
                self.events.append(e)

    def evs(self, **kw):
        with self.lock:
            return [e for e in self.events if all(e.get(k) == v for k, v in kw.items())]

    def wait(self, timeout=15, **kw):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if self.evs(**kw):
                return self.evs(**kw)[-1]
            time.sleep(0.05)
        return None

    def command(self, text):
        with open(self.cmd + ".tmp", "w") as f:
            f.write(text + "\n")
        os.rename(self.cmd + ".tmp", self.cmd)

    def stop(self, timeout=40):
        if self.p.poll() is None:
            self.command("quit")
        try:
            self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()
        time.sleep(0.2)
        return self.p.returncode


async def aapi(*a):
    return await asyncio.to_thread(api, *a)


async def run_call(llm, code, timeout=40, during=None):
    llm.code = code
    st, b = await aapi("POST", "/api/session", {"title": "bridge", "model": {"id": "m", "providerID": "fake"},
                                                "location": {"directory": DIR}})
    sid = b["data"]["id"]
    n0 = len(llm.requests)
    await aapi("POST", f"/api/session/{sid}/prompt", {"text": "Use the AROS tool."})
    if during:
        await during(sid)
    end = time.monotonic() + timeout
    items = None
    while time.monotonic() < end:
        st, b = await aapi("GET", f"/api/session/{sid}/message")
        its = (b or {}).get("data") or []
        if its and its[0].get("type") == "idle":
            items = its
            break
        await asyncio.sleep(0.2)
    return sid, items, llm.requests[n0:]


def content(items):
    parts = tool_parts(items)
    return json.dumps(parts[0]["state"]) if parts else ""


async def main():
    llm = FakeLLM(LLM_PORT).start()
    T = f"tools.{NAME}"

    b = Bridge()
    check("bridge lists the native tools and freezes the selection", b.wait(15, ev="catalog") is not None)
    cat = (b.evs(ev="catalog") or [{}])[-1].get("text", "")
    check("only the selected tools in the catalog", all(n in cat for n in ("list_volumes", "echo", "fail", "sleep")) and "p_hang" not in cat)
    check("connected and attached (notifications/initialized)", b.wait(20, ev="state", text="attached") is not None)

    sid, items, reqs = await run_call(llm, f"return await {T}.list_volumes({{}})")
    end = b.evs(ev="end")
    check("catalog offered to the model under the bridge's name", bool(reqs) and f"{NAME} (5 tools" in reqs[0]["system"])
    ft = final_text(items)
    check("a native call answered through the bridge", bool(end) and end[-1]["outcome"] == "ok" and end[-1]["delivered"] == 1 and
          ft.startswith("RESULT:") and "Error" not in ft, ft[:100])
    check("the session id reached the bridge as correlation", bool(end) and end[-1].get("session") == sid)

    sid, items, _ = await run_call(llm, f'return await {T}.echo({{ n: 3, s: "\\u00e9\\u00e9" }})')
    check("arguments and UTF-8 pass through both ways", '\\u00e9\\u00e9' in json.dumps(final_text(items)) or "éé" in final_text(items),
          final_text(items)[:120])

    sid, items, _ = await run_call(llm, f"return await {T}.fail({{}})")
    check("the native isError result passes through", "device not mounted" in content(items), content(items)[:160])

    n_end = len(b.evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.echo({{ n: 99 }})")
    check("arguments the schema refuses are stopped by the engine, never reach the bridge",
          len(b.evs(ev="end")) == n_end and "Invalid arguments" in content(items), content(items)[:120])
    n_end = len(b.evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.bad({{}})")
    ends = b.evs(ev="end")[n_end:]
    e = ends[-1] if ends else {}
    check("the native JSON-RPC error passes through, distinct (answered, effect done)",
          e.get("outcome") == "ok" and e.get("effect") == "done" and e.get("delivered") == 1 and "Error" in content(items), content(items)[:200])
    obs("native JSON-RPC error as the model sees it", content(items)[:200])

    # Interrupt from the engine during a slow native call.
    async def interrupt(sid):
        await asyncio.sleep(1.5)
        await aapi("POST", f"/api/session/{sid}/interrupt", {})
    n_end = len(b.evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.sleep({{ ms: 8000 }})", during=interrupt)
    b.wait(10, ev="end", text="cancelled by the engine")
    ends = b.evs(ev="end")[n_end:]
    e = ends[-1] if ends else {}
    check("engine interrupt cancels the native call (no answer sent)", e.get("outcome") == "cancelled" and e.get("delivered") == 0 and
          e.get("text") == "cancelled by the engine", json.dumps(e))
    check("the native call stopped early", e.get("ms", 99999) < 5000, str(e.get("ms")))
    obs("effect after the engine's cancel", e.get("effect"))

    # Cancel on AROS (the user) during a slow call: the engine is told, effect unknown.
    async def cancel_local(sid):
        await asyncio.sleep(1.5)
        calls = b.evs(ev="call")
        b.command(f"cancel {calls[-1]['slot']}")
    n_end = len(b.evs(ev="end"))
    sid, items, _ = await run_call(llm, f"return await {T}.sleep({{ ms: 8000 }})", during=cancel_local)
    ends = b.evs(ev="end")[n_end:]
    e = ends[-1] if ends else {}
    check("a cancel on AROS answers the engine with effect unknown", e.get("outcome") == "cancelled" and e.get("effect") == "unknown" and
          e.get("delivered") == 1 and "effect is unknown" in content(items) and "cancelled on AROS" in content(items), content(items)[:220])

    # Busy: 5 concurrent calls from one script, OCA_SLOTS = 4. The refusal is checked by the bridge's
    # structured event (not by the engine's wording) and on the native side: what reached the server.
    n_end, n_ref, n_call, n_nat = len(b.evs(ev="end")), len(b.evs(ev="refused")), len(b.evs(ev="call")), native_starts()
    sid, items, _ = await run_call(llm, "return JSON.stringify(await Promise.allSettled([1,2,3,4,5].map(() => "
                                        f"{T}.sleep({{ ms: 1500 }}))).then(r => r.map(x => x.status)))")
    time.sleep(0.5)
    ends, refs, calls = b.evs(ev="end")[n_end:], b.evs(ev="refused")[n_ref:], b.evs(ev="call")[n_call:]
    nat = native_starts() - n_nat
    txt = content(items)
    obs("five calls from one script", f"{len(calls)} taken, {len(refs)} refused, {nat} reached the native server, "
        f"ms {[x['ms'] for x in ends]}, refused {refs}")
    r = refs[0] if len(refs) == 1 else {}
    check("busy: one refusal event (id, reason busy, effect none, generation, all slots occupied)",
          len(refs) == 1 and r.get("reason") == "busy" and r.get("effect") == "none" and r.get("occupied") == 4 and
          r.get("gen") == b.evs(ev="state", text="attached")[-1]["gen"] and r.get("id") not in [c.get("id") for c in calls], json.dumps(r))
    check("busy: the refused call never reached the native server (4 sleeps started there, 5 sent)",
          nat == 4 and len(calls) == 4, f"native {nat}, taken {len(calls)}")
    check("busy: the four taken are answered; the engine saw four fulfilled and one rejected",
          len(ends) == 4 and all(x["outcome"] == "ok" and x["delivered"] == 1 for x in ends) and
          txt.count('\\"fulfilled\\"') == 4 and txt.count('\\"rejected\\"') == 1, txt[:200])

    # The connection drops during a call: undeliverable, cancelled natively, reconnect, no replay.
    async def drop(sid):
        await asyncio.sleep(1.5)
        b.command("drop")
    n_end, n_call = len(b.evs(ev="end")), len(b.evs(ev="call"))
    gen0 = b.evs(ev="state", text="attached")[-1]["gen"]
    sid, items, _ = await run_call(llm, f"return await {T}.sleep({{ ms: 8000 }})", during=drop)
    b.wait(15, ev="state", text="attached", gen=gen0 + 1)
    ends = b.evs(ev="end")[n_end:]
    e = ends[-1] if ends else {}
    check("a call lost with its connection is recorded undeliverable, effect unknown",
          e.get("delivered") == 0 and e.get("effect") == "unknown" and "undeliverable" in (e.get("text") or ""), json.dumps(e))
    check("the bridge reconnects (new generation, attached)", b.evs(ev="state", text="attached", gen=gen0 + 1) != [])
    time.sleep(4)
    check("no replay: the lost call was submitted once", len(b.evs(ev="call")) == n_call + 1, str(len(b.evs(ev="call")) - n_call))
    obs("what the model saw for the lost call", content(items)[:200])
    sid, items, _ = await run_call(llm, f"return await {T}.list_volumes({{}})")
    check("calls work on the new connection", b.evs(ev="end")[-1]["delivered"] == 1 and b.evs(ev="end")[-1]["gen"] == gen0 + 1)

    rc = b.stop()
    ex = (b.evs(ev="exit") or [{}])[-1]
    check("quit: clean exit, nothing left running", rc == 0 and b.evs(ev="state", text="stopped") != [], f"rc {rc} {json.dumps(ex)}")
    obs("bridge counters", json.dumps(ex))
    if b.err:
        obs("bridge stderr", "".join(b.err)[-800:])
    check("no sanitizer report from the bridge", not any("Sanitizer" in l or "runtime error" in l for l in b.err))

    # The native endpoint absent: the bridge never attaches, retries the listing with backoff.
    d = Bridge(native_port=1, extra_env={"OCA_SECONDS": "4"})
    try:
        d.p.wait(20)
    except subprocess.TimeoutExpired:
        pass
    rc = d.stop(20)
    notes = [x.get("text", "") for x in d.evs(ev="note")]
    check("native endpoint down: no attachment, listing retried", not d.evs(ev="state", text="connecting") and
          sum("did not list" in t for t in notes) >= 2 and rc == 0, f"{len(notes)} notes, rc {rc}")
    check("no sanitizer report (endpoint down)", not any("Sanitizer" in l or "runtime error" in l for l in d.err))

    llm.stop()
    print(f"{results['pass']} passed, {results['fail']} failed")
    return 1 if results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
