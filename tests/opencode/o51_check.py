#!/usr/bin/env python3
"""OpenCode O5.1 on the host: what phase 1 left unrun, with the same bridge (ocabridge) as
bridge_check.py.

    o51_check.py BASE PASSWORD DIR BRIDGE NATIVE_PORT [LLM_PORT]
    env: POSIX_SERVER, POSIX_SERVER_TLS (build/posix_server, build/posix_server_tls), NATIVE_LOG
         (the shared native server's log, as bridge_check.py), WORK (a directory for certificates
         and logs)

- eras: the bridge's native leg in auto, modern and legacy against a dual-era endpoint each, and
  against a modern-only one (NOLEGACY), read from the endpoints' era counters; the engine leg is
  the client-MCP route's own (legacy) whatever the native era;
- several clients in one location: two bridges under different names, called from one script, in
  parallel; a third under a name already attached (collision);
- deterministic cancellation at the two points where a cancel meets a call not yet running
  natively (handed to its worker, armed), by the engine and on AROS, with the worker held there
  (OCA_TEST_GATE) until the cancel was taken;
- WSS on the engine leg (a TLS front for the engine, curl verifying it with OCA_ENGINE_CA) and TLS on
  the native leg (posix_server_tls, the bridge verifying it with OCA_NATIVE_CA), each also with a
  wrong authority.
PASS/FAIL and OBS lines; exit status 1 on any FAIL.
"""
import asyncio
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bridge_check as bc  # noqa: E402  (BASE PW DIR BRIDGE NATIVE [LLM] from argv)
from fake_llm import FakeLLM  # noqa: E402
from o51_tls import TlsFront  # noqa: E402

POSIX = os.environ["POSIX_SERVER"]
POSIX_TLS = os.environ.get("POSIX_SERVER_TLS", "")
WORK = os.environ.get("WORK") or tempfile.mkdtemp(prefix="o51")
check, obs = bc.check, bc.obs
BASE = bc.BASE


class Bridge(bc.Bridge):
    """bridge_check's Bridge under a name of its own, against any engine base."""

    def __init__(self, name, native_port=bc.NATIVE, tools="list_volumes,echo,sleep", extra_env=None, base=None):
        self.cmd = os.path.join(tempfile.mkdtemp(prefix="oca"), "cmd")
        env = dict(os.environ, OPENCODE_PASSWORD=bc.PW, OCA_CMD=self.cmd, OCA_TIMEOUT_MS="30000")
        env.update(extra_env or {})
        self.events, self.err, self.lock, self.name = [], [], threading.Lock(), name
        self.p = subprocess.Popen([bc.BRIDGE, base or BASE, name, f"127.0.0.1:{native_port}", tools, bc.DIR],
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, text=True)
        threading.Thread(target=self.read, daemon=True).start()
        threading.Thread(target=lambda: self.err.extend(self.p.stderr), daemon=True).start()

    def clean(self):
        return not any("Sanitizer" in l or "runtime error" in l for l in self.err)


class Native:
    """A posix_server of its own; its era counters are read when it stops."""

    def __init__(self, port, binary=POSIX, env=None):
        self.log = os.path.join(WORK, f"native-{port}.log")
        self.f = open(self.log, "w")
        self.p = subprocess.Popen([binary, str(port), "600000"], env=dict(os.environ, **(env or {})),
                                  stdout=subprocess.DEVNULL, stderr=self.f)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)

    def starts(self):
        with open(self.log) as f:
            return sum(1 for l in f if l.startswith("sleep start "))

    def stop(self):
        self.p.terminate()
        self.p.wait()
        self.f.close()
        with open(self.log) as f:
            text = f.read()
        m = re.search(r"loop rc=-?\d+ done=(\d+) .* modern=(\d+) legacy=(\d+) version=(\d+)", text)
        return dict(zip(("done", "modern", "legacy", "version"), map(int, m.groups()))) if m else {"log": text[-300:]}


def cert(name):
    """A self-signed P-256 certificate for 127.0.0.1 (its own authority)."""
    crt, key = os.path.join(WORK, name + ".crt"), os.path.join(WORK, name + ".key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
                    "-keyout", key, "-out", crt, "-days", "2", "-subj", "/CN=127.0.0.1",
                    "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost"], check=True, capture_output=True)
    return crt, key


def output(items):
    """What the tool call gave the model (the state's output), or the whole state if none."""
    parts = bc.tool_parts(items or [])
    st = dict(parts[0]["state"]) if parts else {}
    st.pop("input", None)                   # the code differs by the tool's name
    return json.dumps(st.get("output", st), sort_keys=True) + bc.final_text(items)


async def call(llm, code):
    sid, items, reqs = await bc.run_call(llm, code)
    return output(items), reqs


async def eras(llm):
    nat = {e: Native(p) for e, p in (("auto", 18771), ("modern", 18772), ("legacy", 18773))}
    nl = Native(18774, env={"NOLEGACY": "1"})
    br = {e: Bridge(f"era{e}", native_port=int(n.p.args[1]), extra_env={"OCA_ERA": e}) for e, n in nat.items()}
    bl = {e: Bridge(f"nl{e}", native_port=18774, extra_env={"OCA_ERA": e, "OCA_SECONDS": "25" if e == "legacy" else "0"})
          for e in ("auto", "legacy")}
    att = {e: b.wait(20, ev="state", text="attached") is not None for e, b in br.items()}
    check("eras: the bridge attaches with its native leg in auto, modern and legacy", all(att.values()), str(att))
    seen = {}
    for e in br:
        txt, reqs = await call(llm, f"return await tools.era{e}.list_volumes({{}})")
        seen[e] = txt.replace(f"era{e}.", "NAME.")      # the metadata names the attachment
    check("eras: the engine gets the same answer whatever the native era", len(set(seen.values())) == 1 and "Work" in seen["auto"],
          json.dumps(seen)[:1500])
    nla = bl["auto"].wait(20, ev="state", text="attached") is not None
    txt, _ = await call(llm, "return await tools.nlauto.list_volumes({})") if nla else ("", None)
    check("eras: auto attaches to a modern-only endpoint (NOLEGACY) and is answered", nla and "Work" in txt, txt[:80])
    time.sleep(3)
    nll = bl["legacy"]
    check("eras: legacy never attaches to a modern-only endpoint (the listing is refused for its version)",
          not nll.evs(ev="state", text="attached") and any("did not list" in x.get("text", "") for x in nll.evs(ev="note")),
          json.dumps(nll.evs(ev="note")[-1:]))
    for b in list(br.values()) + list(bl.values()):
        b.stop()
    cnt = {e: n.stop() for e, n in nat.items()}
    cnl = nl.stop()
    obs("eras: native endpoints' counters", json.dumps({**cnt, "nolegacy": cnl}))
    check("eras: auto and modern were served modern only, legacy legacy only (the endpoints' counters)",
          cnt["auto"].get("modern", 0) > 0 and cnt["auto"].get("legacy") == 0 and
          cnt["modern"].get("modern", 0) > 0 and cnt["modern"].get("legacy") == 0 and
          cnt["legacy"].get("legacy", 0) > 0 and cnt["legacy"].get("modern") == 0 and
          all(c.get("version") == 0 for c in cnt.values()), json.dumps(cnt))
    check("eras: the modern-only endpoint served auto modern and refused legacy for its version, never served it",
          cnl.get("modern", 0) > 0 and cnl.get("legacy") == 0 and cnl.get("version", 0) > 0, json.dumps(cnl))
    check("eras: no sanitizer report", all(b.clean() for b in list(br.values()) + list(bl.values())))


async def clients(llm):
    a, b = Bridge("arosa"), Bridge("arosb")
    ok = a.wait(20, ev="state", text="attached") and b.wait(20, ev="state", text="attached")
    check("clients: two bridges attached in one location under different names", bool(ok))
    t0 = time.monotonic()
    txt, reqs = await call(llm, "return JSON.stringify(await Promise.all([tools.arosa.sleep({ ms: 2000 }), "
                                "tools.arosb.sleep({ ms: 2000 })]))")
    dt = time.monotonic() - t0
    ea, eb = a.evs(ev="end"), b.evs(ev="end")
    sysp = reqs[0]["system"] if reqs else ""
    check("clients: both catalogs offered to the model", "arosa" in sysp and "arosb" in sysp)
    check("clients: one script called both; each bridge took exactly its own call, both answered",
          len(ea) == 1 and len(eb) == 1 and ea[0]["outcome"] == "ok" and eb[0]["outcome"] == "ok" and
          ea[0]["delivered"] == 1 and eb[0]["delivered"] == 1, f"{json.dumps(ea)} {json.dumps(eb)}")
    obs("clients: two 2 s calls, one per bridge, in parallel", f"{dt:.1f} s end to end; native ms {ea[0].get('ms') if ea else None}, "
        f"{eb[0].get('ms') if eb else None}")
    # A third under a name already attached.
    c = Bridge("arosa")
    time.sleep(4)
    obs("clients: a second attachment named arosa", json.dumps((c.evs(ev="state") + c.evs(ev="note"))[-4:]) + " | first: " +
        json.dumps((a.evs(ev="state") + a.evs(ev="note"))[-3:]))
    n0 = len(a.evs(ev="call")) + len(c.evs(ev="call"))
    txt, _ = await call(llm, "return await tools.arosa.list_volumes({})")
    n1 = len(a.evs(ev="call")) + len(c.evs(ev="call"))
    check("clients: under a name collision a call reaches exactly one attachment, and is answered",
          n1 - n0 == 1 and "Work" in txt, f"calls {n1 - n0}: {txt[:80]}")
    for x in (a, b, c):
        x.stop()
    check("clients: no sanitizer report", a.clean() and b.clean() and c.clean())


async def cancels(llm):
    b = Bridge("arosgate", extra_env={"OCA_TEST_GATE": "1"})
    check("cancel: the gated bridge attached", b.wait(20, ev="state", text="attached") is not None)

    async def case(where, by):
        n_gate, n_note, n_end, nat0 = len(b.evs(ev="gate")), len(b.evs(ev="note")), len(b.evs(ev="end")), bc.native_starts()
        llm.code = "return await tools.arosgate.sleep({ ms: 3000 })"
        st, r = await bc.aapi("POST", "/api/session", {"title": "gate", "model": {"id": "m", "providerID": "fake"},
                                                      "location": {"directory": bc.DIR}})
        sid = r["data"]["id"]
        await bc.aapi("POST", f"/api/session/{sid}/prompt", {"text": "Use the AROS tool."})

        def gate_n(k):
            end = time.monotonic() + 20
            while time.monotonic() < end:
                g = b.evs(ev="gate")[n_gate:]
                if len(g) >= k:
                    return g[k - 1]
                time.sleep(0.02)
            return None
        g = gate_n(1)
        if where == "armed" and g and g["where"] == "handed":
            b.command("release")
            g = gate_n(2)
        if not g or g["where"] != where:
            check(f"cancel {where}/{by}: held at the gate", False, json.dumps(b.evs(ev="gate")[n_gate:]))
            return
        slot = g["slot"]
        if by == "engine":
            await bc.aapi("POST", f"/api/session/{sid}/interrupt", {})
        else:
            b.command(f"cancel {slot}")
        want = "armed" if where == "armed" else "taken, not armed"
        end = time.monotonic() + 15
        while time.monotonic() < end and not any(f"cancel slot {slot}: {want}" == x.get("text") for x in b.evs(ev="note")[n_note:]):
            time.sleep(0.02)
        took = any(f"cancel slot {slot}: {want}" == x.get("text") for x in b.evs(ev="note")[n_note:])
        b.command("release")
        for _ in range(750):
            if len(b.evs(ev="end")) > n_end:
                break
            time.sleep(0.02)
        ends = b.evs(ev="end")[n_end:]
        e = ends[-1] if ends else {}
        time.sleep(0.5)
        nat = bc.native_starts() - nat0
        deliv = 0 if by == "engine" else 1
        check(f"cancel {where} by the {by}: the cancel met the call {want}; cancelled, effect none, nothing reached the native server",
              took and e.get("outcome") == "cancelled" and e.get("effect") == "none" and e.get("delivered") == deliv and nat == 0,
              f"took {took} end {json.dumps(e)} native {nat}")
        # wait for the session to settle
        for _ in range(100):
            st, r = await bc.aapi("GET", f"/api/session/{sid}/message")
            its = (r or {}).get("data") or []
            if its and its[0].get("type") == "idle":
                break
            await asyncio.sleep(0.1)
        if by == "aros":
            obs(f"cancel {where} on AROS: what the model saw", output(its)[:240])

    for where in ("handed", "armed"):
        for by in ("engine", "aros"):
            await case(where, by)
    # Held at both gates and let go: the call runs and is answered.
    n_end, nat0, n_g = len(b.evs(ev="end")), bc.native_starts(), len(b.evs(ev="gate"))

    async def go(sid):
        for k in (1, 2):
            for _ in range(500):
                if len(b.evs(ev="gate")) >= n_g + k:
                    break
                await asyncio.sleep(0.02)
            b.command("release")
            await asyncio.sleep(0.3)
    txt, _ = await call_during(llm, "return await tools.arosgate.sleep({ ms: 300 })", go)
    ends = b.evs(ev="end")[n_end:]
    check("cancel: held at both gates and let go, the call runs once and is answered",
          len(ends) == 1 and ends[0]["outcome"] == "ok" and ends[0]["delivered"] == 1 and bc.native_starts() - nat0 == 1,
          json.dumps(ends))
    b.stop()
    check("cancel: no sanitizer report", b.clean())


async def call_during(llm, code, during):
    sid, items, _ = await bc.run_call(llm, code, during=during)
    return output(items), sid


async def wss(llm):
    good, gkey = cert("front")
    wrong, _ = cert("wrong")
    front = TlsFront(("127.0.0.1", 4443), good, gkey)
    base = "https://127.0.0.1:4443"
    b = Bridge("aroswss", base=base, extra_env={"OCA_ENGINE_CA": good})
    att = b.wait(25, ev="state", text="attached")
    check("wss: the bridge attaches through TLS, verifying the engine's certificate", att is not None,
          json.dumps((b.evs(ev="state") + b.evs(ev="note"))[-3:]))
    txt, _ = await call(llm, "return await tools.aroswss.list_volumes({})")
    check("wss: a call over wss is answered", "Work" in txt and b.evs(ev="end")[-1:] and b.evs(ev="end")[-1]["delivered"] == 1, txt[:80])
    b.stop()
    w = Bridge("aroswrong", base=base, extra_env={"OCA_ENGINE_CA": wrong, "OCA_SECONDS": "6"})
    try:
        w.p.wait(30)
    except subprocess.TimeoutExpired:
        pass
    w.stop(20)
    notes = [x.get("text", "") for x in w.evs(ev="note")] + [x.get("text", "") for x in w.evs(ev="state")]
    check("wss: a wrong authority never attaches (curl refuses the certificate)",
          not w.evs(ev="state", text="attached") and any("verify result" in t for t in notes),
          next((t for t in notes if "verify" in t), notes[-1:]))
    front.close()
    check("wss: no sanitizer report", b.clean() and w.clean())


async def native_tls(llm):
    if not POSIX_TLS:
        obs("native TLS", "skipped: no POSIX_SERVER_TLS")
        return
    crt, key = cert("native")
    wrong, _ = cert("nwrong")
    n = Native(18776, binary=POSIX_TLS, env={"TLS_CERT": crt, "TLS_KEY": key})
    b = Bridge("arostls", native_port=18776, extra_env={"OCA_NATIVE_CA": crt, "OCA_ERA": "auto"})
    att = b.wait(25, ev="state", text="attached")
    check("native TLS: the bridge lists the native tools over TLS, verified, and attaches", att is not None,
          json.dumps(b.evs(ev="note")[-2:]))
    txt, _ = await call(llm, "return await tools.arostls.list_volumes({})")
    check("native TLS: a call over TLS is answered", "Work" in txt, txt[:80])
    b.stop()
    w = Bridge("arostlsw", native_port=18776, extra_env={"OCA_NATIVE_CA": wrong, "OCA_SECONDS": "6"})
    try:
        w.p.wait(30)
    except subprocess.TimeoutExpired:
        pass
    w.stop(20)
    c = n.stop()
    with open(n.log) as f:
        tl = [l.strip() for l in f if l.startswith("tls handshakes")]
    check("native TLS: a wrong authority never attaches, nothing is listed",
          not w.evs(ev="state", text="attached") and any("did not list" in x.get("text", "") for x in w.evs(ev="note")),
          json.dumps(w.evs(ev="note")[-1:]))
    obs("native TLS: the endpoint", f"{json.dumps(c)} {tl}")
    check("native TLS: no sanitizer report", b.clean() and w.clean())


async def main():
    llm = FakeLLM(bc.LLM_PORT).start()
    parts = sys.argv[7].split(",") if len(sys.argv) > 7 else ["eras", "clients", "cancels", "wss", "native_tls"]
    for p in parts:
        await globals()[p](llm)
    llm.stop()
    print(f"{bc.results['pass']} passed, {bc.results['fail']} failed")
    return 1 if bc.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
