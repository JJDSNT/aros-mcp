#!/usr/bin/env python3
"""OpenCode O5.1 on hosted AROS (tests/aros/oc51.script): eras, several clients, deterministic
cancellation, WSS and native TLS, through mcp.library with mcpattach (NOGUI) as the bridge. Run by
run_aros_host.sh with CHECK=aros51_check.py and CERTS (the directory of aros51_certs.sh).

    aros51_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Each bridge writes AROS_OUT/NAME.log and reads AROS_OUT/NAME.cmd. At the end the bridges are told
to quit, the script stops the endpoints, and their counters (era, test_sleep runs, TLS) are read
from AROS_OUT/nPORT.log. PASS/FAIL and OBS lines.
"""
import asyncio
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402  (reads BASE PASSWORD ENGINE_DIR AROS_OUT from argv)
from o51_tls import TlsFront  # noqa: E402

CERTS = os.environ["CERTS"]
check, obs = ac.check, ac.obs
NAMES = ["eraauto", "eramodern", "eralegacy", "nlauto", "nllegacy", "arosa", "arosb", "arosgate", "aroswss", "aroswrong",
         "arostls", "arostlsw"]


class L:
    """One bridge's log and command file."""

    def __init__(self, name):
        self.name, self.log, self.cmd = name, os.path.join(ac.OUT, name + ".log"), os.path.join(ac.OUT, name + ".cmd")

    def evs(self, **kw):
        ac.LOG = self.log
        return ac.evs(**kw)

    def wait(self, timeout, **kw):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            e = self.evs(**kw)
            if e:
                return e[-1]
            time.sleep(0.2)
        return None

    def command(self, text):
        # mcpattach reads one command per poll (100 ms) and deletes the file: wait until it did.
        for _ in range(100):
            if not os.path.exists(self.cmd):
                break
            time.sleep(0.05)
        with open(self.cmd + ".tmp", "w") as f:
            f.write(text + "\n")
        os.rename(self.cmd + ".tmp", self.cmd)


B = {n: L(n) for n in NAMES}


def output(items):
    parts = ac.tool_parts(items or [])
    st = dict(parts[0]["state"]) if parts else {}
    st.pop("input", None)
    return json.dumps(st.get("output", st), sort_keys=True) + ac.final_text(items)


async def call(llm, code):
    sid, items, reqs = await ac.run_call(llm, code)
    return output(items), reqs, sid


def attached(name, t=90):
    return B[name].wait(t, ev="state", text="attached") is not None


async def eras(llm):
    att = {e: attached(f"era{e}") for e in ("auto", "modern", "legacy")}
    check("eras: the bridge attaches with its native leg in auto, modern and legacy (mcp.library's MCPC_Era)", all(att.values()), str(att))
    seen = {}
    for e in ("auto", "modern", "legacy"):
        txt, _, _ = await call(llm, f"return await tools.era{e}.list_volumes({{}})")
        seen[e] = txt.replace(f"era{e}.", "NAME.")
    check("eras: the engine gets the same answer whatever the native era", len(set(seen.values())) == 1 and "RAM Disk" in seen["auto"],
          json.dumps(seen)[:600])
    ok = attached("nlauto")
    txt = (await call(llm, "return await tools.nlauto.list_volumes({})"))[0] if ok else ""
    check("eras: auto attaches to a modern-only endpoint (NOLEGACY) and is answered", ok and "RAM Disk" in txt, txt[:100])
    nll = B["nllegacy"]
    check("eras: legacy never attaches to a modern-only endpoint (its listing refused for its version)",
          not nll.evs(ev="state", text="attached") and any("did not list" in x.get("text", "") for x in nll.evs(ev="note")),
          json.dumps(nll.evs(ev="note")[-1:]))


async def clients(llm):
    ok = attached("arosa") and attached("arosb")
    check("clients: two bridges attached in one location under different names", ok)
    t0 = time.monotonic()
    txt, reqs, _ = await call(llm, "return JSON.stringify(await Promise.all([tools.arosa.test_sleep({ ms: 2000 }), "
                                   "tools.arosb.test_sleep({ ms: 2000 })]))")
    dt = time.monotonic() - t0
    ea, eb = B["arosa"].evs(ev="end"), B["arosb"].evs(ev="end")
    sysp = reqs[0]["system"] if reqs else ""
    check("clients: both catalogs offered to the model", "arosa" in sysp and "arosb" in sysp)
    check("clients: one script called both; each bridge took exactly its own call, both answered",
          len(ea) == 1 and len(eb) == 1 and ea[0]["outcome"] == "ok" and eb[0]["outcome"] == "ok" and
          ea[0]["delivered"] == 1 and eb[0]["delivered"] == 1, f"{json.dumps(ea)} {json.dumps(eb)}")
    obs("clients: two 2 s calls, one per bridge, one endpoint (its plain tools run one at a time: max_sync = workers - 1 = 1)", f"{dt:.1f} s end to end; native ms "
        f"{ea[0].get('ms') if ea else None}, {eb[0].get('ms') if eb else None}")


async def cancels(llm):
    g = B["arosgate"]
    check("cancel: the gated bridge attached", attached("arosgate"))

    async def case(where, by):
        n_note, n_end = len(g.evs(ev="note")), len(g.evs(ev="end"))
        gates0 = [x for x in g.evs(ev="note") if x.get("text", "").startswith("gate ")]
        llm.code = "return await tools.arosgate.test_sleep({ ms: 3000 })"
        st, r = await ac.aapi("POST", "/api/session", {"title": "gate", "model": {"id": "m", "providerID": "fake"},
                                                      "location": {"directory": ac.DIR}})
        sid = r["data"]["id"]
        await ac.aapi("POST", f"/api/session/{sid}/prompt", {"text": "Use the AROS tool."})

        def gates():
            return [x for x in g.evs(ev="note") if x.get("text", "").startswith("gate ")][len(gates0):]

        def gate_n(k):
            end = time.monotonic() + 30
            while time.monotonic() < end:
                if len(gates()) >= k:
                    return gates()[k - 1]
                time.sleep(0.1)
            return None
        x = gate_n(1)
        if where == "armed" and x and x["text"].startswith("gate handed"):
            g.command("release")
            x = gate_n(2)
        if not x or not x["text"].startswith(f"gate {where}"):
            check(f"cancel {where} by the {by}: held at the gate", False, json.dumps(gates()))
            return
        slot = x["slot"]
        if by == "engine":
            await ac.aapi("POST", f"/api/session/{sid}/interrupt", {})
        else:
            g.command(f"cancel {slot}")
        want = "armed" if where == "armed" else "taken, not armed"
        end = time.monotonic() + 20
        while time.monotonic() < end and not any(y.get("text") == f"cancel slot {slot}: {want}" for y in g.evs(ev="note")[n_note:]):
            time.sleep(0.1)
        took = any(y.get("text") == f"cancel slot {slot}: {want}" for y in g.evs(ev="note")[n_note:])
        g.command("release")
        end = time.monotonic() + 20
        while time.monotonic() < end and len(g.evs(ev="end")) <= n_end:
            time.sleep(0.1)
        e = (g.evs(ev="end")[n_end:] or [{}])[-1]
        deliv = 0 if by == "engine" else 1
        ok = took and e.get("outcome") == "cancelled" and e.get("effect") == "none" and e.get("delivered") == deliv
        check(f"cancel {where} by the {by}: the cancel met the call {want}; cancelled, effect none (mcp.library's MCPF_NONE)",
              ok, f"took {took} end {json.dumps(e)}")
        for _ in range(100):
            st, r = await ac.aapi("GET", f"/api/session/{sid}/message")
            its = (r or {}).get("data") or []
            if its and its[0].get("type") == "idle":
                break
            await asyncio.sleep(0.2)

    for where in ("handed", "armed"):
        for by in ("engine", "aros"):
            await case(where, by)
    n_end = len(g.evs(ev="end"))
    n_g = len([x for x in g.evs(ev="note") if x.get("text", "").startswith("gate ")])

    async def go(sid):
        for k in (1, 2):
            for _ in range(300):
                if len([x for x in g.evs(ev="note") if x.get("text", "").startswith("gate ")]) >= n_g + k:
                    break
                await asyncio.sleep(0.1)
            g.command("release")
            await asyncio.sleep(0.5)
    sid, items, _ = await ac.run_call(llm, "return await tools.arosgate.test_sleep({ ms: 300 })", during=go)
    ends = g.evs(ev="end")[n_end:]
    check("cancel: held at both gates and let go, the call runs once and is answered",
          len(ends) == 1 and ends[0]["outcome"] == "ok" and ends[0]["delivered"] == 1, json.dumps(ends))


async def wss(llm):
    ok = attached("aroswss")
    check("wss: mcpattach attaches through TLS (contrib's libcurl and OpenSSL on AROS), verifying the engine", ok,
          json.dumps(B["aroswss"].evs(ev="state")[-2:] + B["aroswss"].evs(ev="note")[-2:]))
    txt = (await call(llm, "return await tools.aroswss.list_volumes({})"))[0] if ok else ""
    check("wss: a call over wss is answered", "RAM Disk" in txt, txt[:100])
    w = B["aroswrong"]
    notes = [x.get("text", "") for x in w.evs(ev="state") + w.evs(ev="note")]
    check("wss: a wrong authority never attaches (curl refuses the certificate)",
          not w.evs(ev="state", text="attached") and any("verify result" in t or "certificate" in t for t in notes),
          next((t for t in notes if "verify" in t or "certificate" in t), notes[-1:]))


async def native_tls(llm):
    ok = attached("arostls")
    check("native TLS: the bridge lists the AROS TLS endpoint's tools, verified (mcptls.library), and attaches", ok,
          json.dumps(B["arostls"].evs(ev="note")[-2:]))
    txt = (await call(llm, "return await tools.arostls.list_volumes({})"))[0] if ok else ""
    check("native TLS: a call over TLS is answered", "RAM Disk" in txt, txt[:100])
    w = B["arostlsw"]
    check("native TLS: a wrong authority never attaches, nothing is listed",
          not w.evs(ev="state", text="attached") and any("did not list" in x.get("text", "") for x in w.evs(ev="note")),
          json.dumps(w.evs(ev="note")[-1:]))


def counters(port):
    try:
        with open(os.path.join(ac.OUT, f"n{port}.log"), encoding="latin-1") as f:
            t = f.read()
    except OSError:
        return {}
    c = {}
    m = re.search(r"eras: modern (\d+) legacy (\d+) version-refused (\d+)", t)
    if m:
        c.update(zip(("modern", "legacy", "version"), map(int, m.groups())))
    m = re.search(r"test_sleep runs (\d+)", t)
    if m:
        c["sleeps"] = int(m.group(1))
    m = re.search(r"stopped rc -?\d+: accepted (\d+) done (\d+)", t)
    if m:
        c["accepted"], c["done"] = int(m.group(1)), int(m.group(2))
    return c


async def main():
    llm = ac.FakeLLM(18100).start()
    front = TlsFront(("192.168.166.1", 4443), os.path.join(CERTS, "front.crt"), os.path.join(CERTS, "front.key"),
                     ("192.168.166.1", 4096))
    for part in (eras, clients, cancels, wss, native_tls):
        await part(llm)
    for n in NAMES:
        B[n].command("quit")
    end = time.monotonic() + 60
    while time.monotonic() < end and not all(B[n].evs(ev="state", text="stopped") for n in NAMES):
        time.sleep(0.5)
    left = [n for n in NAMES if not B[n].evs(ev="state", text="stopped")]
    check("every bridge stopped on quit", not left, str(left))
    open(os.path.join(ac.OUT, "bridges-done"), "w").close()
    end = time.monotonic() + 60
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "all-done")):
        time.sleep(0.5)
    c = {p: counters(p) for p in (8765, 8771, 8772, 8773, 8774, 8775, 8443)}
    obs("endpoints' counters", json.dumps(c))
    check("eras: auto and modern were served modern only, legacy legacy only (the endpoints' era counters)",
          c[8771].get("modern", 0) > 0 and c[8771].get("legacy") == 0 and c[8772].get("modern", 0) > 0 and c[8772].get("legacy") == 0
          and c[8773].get("legacy", 0) > 0 and c[8773].get("modern") == 0, json.dumps({k: c[k] for k in (8771, 8772, 8773)}))
    check("eras: the modern-only endpoint served auto modern and refused legacy for its version, never served it",
          c[8774].get("modern", 0) > 0 and c[8774].get("legacy") == 0 and c[8774].get("version", 0) > 0, json.dumps(c[8774]))
    check("cancel: of the gated endpoint's test_sleep, only the call let go ran (the four cancelled never reached it)",
          c[8775].get("sleeps") == 1, json.dumps(c[8775]))
    check("clients: the shared endpoint ran exactly the two parallel calls", c[8765].get("sleeps") == 2, json.dumps(c[8765]))
    obs("TLS front", f"handshakes {front.handshakes}")
    front.close()
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
