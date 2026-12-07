#!/usr/bin/env python3
"""ISSUE-0024 O10, the integrated bench that closes phase 2 (tests/aros/ocapp10.script; plan in
AI_context/research/2026-12-07-o10-plan.md). Run by run_aros_host.sh with CHECK=app_o10_check.py,
CERTS, AROS_HOST_TAP=1. The 1.0.0 app bridges mod (modern only, on AROS), leg (legacy only, the
host's era_stub.py) and badname (TLS, trusted authority, wrong name). Only the gaps:

  G1  legacy and modern servers upstream at once through the hub and the app;
  G2  a TLS name mismatch through the hub and the app: stopped, not retried;
  G3  cancellation in both directions through oca_multi and the hub:
      engine -> server: the engine interrupts the session during mod.test_sleep; the call ends
                        early (the server stopped sleeping), the server counts a cancel;
      server -> engine: mod stops during a call; the bridge ends the call, not ok, and the engine's
                        turn ends instead of hanging;
  G4  mod started again while attached: only mod goes and comes back (a new attachment); leg
      untouched; no replay, by the servers' own counters (test_sleep runs on the new mod 0; the
      stub's executed calls equal the calls sent).
Then the passive end checks (list rebuilds, no credential, the app's end). PASS/FAIL and OBS lines;
the first failure of G1 stops the run (the later steps depend on it)."""
import asyncio
import json
import os
import re
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SHOTS = os.path.abspath(os.path.join(ac.OUT, "..", ".."))
STATS = os.path.join(SHOTS, "o10-leg-stats.json")
CODE1 = "const a = await tools.mod.list_volumes({}); const b = await tools.leg.echo({ text: 'o10' }); return {a, b};"
SLEEP = "return await tools.mod.test_sleep({ ms: 15000 });"


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def notes(what, name=None, text=None):
    return [l for l in read("servers.log").splitlines()
            if l.startswith(what + " ") and (name is None or l.split(" ")[1] == name) and (text is None or text in l)]


def wait(pred, timeout, step=0.5):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        v = pred()
        if v:
            return v
        if os.path.exists(os.path.join(ac.OUT, "app-exit.txt")):
            break
        time.sleep(step)
    return pred()


def stub():
    try:
        with open(STATS) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def counters(log):
    t = read(log)
    g = lambda pat: int(m.group(1)) if (m := re.search(pat, t)) else None  # noqa: E731
    return {"done": g(r"done (\d+)"), "cancelled": g(r"cancelled (\d+)"), "runs": g(r"test_sleep runs (\d+)"),
            "modern": g(r"eras: modern (\d+)"), "legacy": g(r"legacy (\d+) version"), "tls_failed": g(r"failed (\d+), refused")}


def touch(name):
    open(os.path.join(ac.OUT, name), "w").close()


def ended(name, n0, timeout):
    """The first BRIDGECALL of NAME after the first n0, and the seconds it took."""
    t0 = time.monotonic()
    ok = wait(lambda: len(notes("BRIDGECALL", name)) > n0, timeout)
    return (notes("BRIDGECALL", name)[n0] if ok else None), time.monotonic() - t0


async def main():
    leg = subprocess.Popen([sys.executable, os.path.join(HERE, "..", "host", "era_stub.py"), "18790", STATS, "--host", "192.168.166.1"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    llm = ac.FakeLLM(18100).start()
    llm.code = CODE1
    try:
        # G1 and G2: the managed file applied; the app's PROMPT runs CODE1
        wait(lambda: notes("BRIDGE", "mod", "attached") and notes("BRIDGE", "leg", "attached") and notes("BRIDGESERVER", "badname", "stopped"), 150)
        for l in notes("APPLY") + notes("APPLYREFUSED") + notes("MEM") + notes("BRIDGEFAILED") + notes("BRIDGESERVER"):
            ac.obs("note", l)
        g1 = bool(notes("BRIDGE", "mod", "attached") and notes("BRIDGE", "leg", "attached"))
        ac.check("G1 mod (modern only, on AROS) and leg (legacy only, on the host) bridged and attached at once",
                 g1, notes("BRIDGE", "mod") + notes("BRIDGE", "leg"))
        if not g1:
            return 1
        ok = wait(lambda: any(": ok " in l for l in notes("BRIDGECALL", "mod")) and any(": ok " in l for l in notes("BRIDGECALL", "leg")), 90)
        ac.check("G1 one turn answered through both eras (mod.list_volumes, leg.echo)", bool(ok), notes("BRIDGECALL"))
        if not ok:
            return 1
        s = stub()
        ac.obs("leg's stub after the first turn", json.dumps({k: s.get(k) for k in ("received", "executed_calls")}))
        ac.check("G1 leg served in the legacy era (initialize and tools/call received by the legacy-only stub)",
                 (s.get("received") or {}).get("initialize", 0) >= 1 and s.get("executed_calls", 0) == 1, s.get("received"))
        bad = notes("BRIDGESERVER", "badname")
        ac.check("G2 badname: TLS refused (a trusted authority, the wrong name), stopped, never attached",
                 any("stopped" in l and "tls" in l.lower() for l in bad) and not notes("BRIDGE", "badname", "attached"), bad + notes("BRIDGE", "badname"))

        # G3, engine -> server: the engine interrupts the session during mod.test_sleep (15 s)
        async def interrupt(sid):
            await asyncio.sleep(4)
            await ac.aapi("POST", f"/api/session/{sid}/interrupt", {})
        n0 = len(notes("BRIDGECALL", "mod"))
        t0 = time.monotonic()
        sid, items, _ = await ac.run_call(llm, SLEEP, timeout=40, during=interrupt)
        line, _ = ended("mod", n0, 20)
        dt = time.monotonic() - t0
        ac.obs("G3 engine -> server: the bridge's end of the call", f"{line} after {dt:.1f} s")
        ac.check("G3 engine -> server: the engine's interrupt ended mod.test_sleep early (< 12 s of 15), outcome cancelled",
                 bool(line) and "test_sleep: cancelled" in line and dt < 12, f"{line}; {dt:.1f} s")

        # G3, server -> engine: mod stops during a call
        async def kill(sid):
            await asyncio.sleep(4)
            touch("kill-mod")
        n0 = len(notes("BRIDGECALL", "mod"))
        leg0 = len(notes("BRIDGE", "leg"))
        t0 = time.monotonic()
        sid, items, _ = await ac.run_call(llm, SLEEP, timeout=40, during=kill)
        line, _ = ended("mod", n0, 20)
        dt = time.monotonic() - t0
        ac.obs("G3 server -> engine: the bridge's end of the call", f"{line} after {dt:.1f} s; engine turn idle {items is not None}")
        ac.check("G3 server -> engine: mod stopped during the call; the bridge ended it, not ok, before the 15 s sleep",
                 bool(line) and "test_sleep: ok" not in line and dt < 14, f"{line}; {dt:.1f} s")
        ac.check("G3 server -> engine: the engine's turn ended (not left waiting)", items is not None, "turn still running after 40 s")
        wait(lambda: os.path.exists(os.path.join(ac.OUT, "stage.killed")), 20)
        c1 = wait(lambda: (lambda c: c if c["runs"] is not None else None)(counters("nmod1.log")), 20) or counters("nmod1.log")
        ac.obs("mod (first instance) at its stop", f"{c1} {read('nmod1.log').strip().splitlines()[-5:]}")
        ac.check("mod's own counters: two test_sleep runs, at least one cancelled; modern only (legacy 0)",
                 c1["runs"] == 2 and (c1["cancelled"] or 0) >= 1 and (c1["modern"] or 0) > 0 and c1["legacy"] == 0, c1)

        # G4: mod comes back; leg isolated; no replay
        ma = len(notes("BRIDGE", "mod", "attached"))
        touch("start-mod")
        ok = wait(lambda: len(notes("BRIDGE", "mod", "attached")) > ma, 60)
        ac.check("G4 mod attached again by itself once its server was back (a new attachment)", bool(ok), notes("BRIDGE", "mod")[-4:])
        legl = notes("BRIDGE", "leg")[leg0:]
        ac.check("G4 leg isolated: no state change while mod went and came back", not legl, legl)
        n0m, n0l = len(notes("BRIDGECALL", "mod")), len(notes("BRIDGECALL", "leg"))
        sid, items, _ = await ac.run_call(llm, CODE1, timeout=60)
        ok = wait(lambda: len(notes("BRIDGECALL", "mod")) > n0m and len(notes("BRIDGECALL", "leg")) > n0l, 30)
        last = notes("BRIDGECALL", "mod")[n0m:] + notes("BRIDGECALL", "leg")[n0l:]
        ac.check("G4 a turn after the restart answered through both (mod.list_volumes, leg.echo)",
                 bool(ok) and all(": ok " in l for l in last), last)
        ac.obs("screenshot, the list", f"{SHOTS}/o10-servers.png from {ac.screenshot(os.path.join(SHOTS, 'o10-servers.png'))}")
        s = stub()
        ac.check("G4 no replay on leg: the stub carried out exactly the 2 calls sent", s.get("executed_calls") == 2, s.get("executed_calls"))

        # the end: mod2's counters are printed when the script stops it, after the app
        wait(lambda: os.path.exists(os.path.join(ac.OUT, "all-done")), 300, 1)
        c2 = counters("nmod2.log")
        ac.obs("mod (second instance) at its stop", f"{c2} {read('nmod2.log').strip().splitlines()[-5:]}")
        ac.check("G4 no replay on mod: the new instance ran test_sleep 0 times (and served the turn after the restart)",
                 c2["runs"] == 0 and (c2["done"] or 0) >= 1, c2)
        cb = counters("nbad.log")
        ac.obs("badname's endpoint at its stop", read("nbad.log").strip().splitlines()[-3:])
        ac.check("G2 badname not retried: one stopped note, the endpoint saw at most one failed handshake",
                 len(notes("BRIDGESERVER", "badname", "stopped")) == 1 and (cb["tls_failed"] or 0) <= 1 and (cb["done"] or 0) == 0, (notes("BRIDGESERVER", "badname"), cb))
        out = read("app.out")
        ac.check("the app ended by itself (SECS) with its summary and an rc", " desktop: " in out and re.search(r"^rc \d+", out, re.M) is not None, out[-200:])
        ac.check("the bridge ended with the app", bool(notes("BRIDGEEND")), notes("BRIDGEEND"))
        for l in notes("MEM") + notes("BRIDGEEND"):
            ac.obs("note", l)
        endl = next((x for x in read("servers.log").splitlines() if x.startswith("SERVERS_END ")), "")
        mm = re.search(r"rebuilds (\d+) redraws (\d+) longest_ticks (\d+)", endl)
        ac.check("every rebuild of the list within 2 DateStamp ticks (40 ms)", bool(mm) and int(mm.group(3)) <= 2, endl or "-")
        leaks = [f for f in os.listdir(ac.OUT) if not os.path.isdir(os.path.join(ac.OUT, f)) and f != "serve.log" and ac.PW in read(f)]
        ac.check("no password in anything written on AROS", not leaks, leaks)
        return 1 if ac.results["fail"] else 0
    finally:
        print(f"{ac.results['pass']} passed, {ac.results['fail']} failed", flush=True)
        llm.stop()
        leg.terminate()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(asyncio.run(main()))
