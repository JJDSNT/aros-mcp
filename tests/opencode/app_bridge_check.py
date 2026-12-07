#!/usr/bin/env python3
"""ISSUE-0024 O8(b) with O9: the patched app bridges several MCP servers for the engine at once
(tests/aros/ocapp8b.script). Run by run_aros_host.sh with CHECK=app_bridge_check.py, CERTS (ntoken,
nwrong), AROS_HOST_TAP=1.

    app_bridge_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Every server listens on AROS's loopback, out of the engine's reach: arda (ardamcp, plaintext, lab),
aros (mcpserver, TLS verified with the app's BRIDGECA, a token), wrong (the same with a wrong token),
late (started when this checker asks, removed by MCPREMOVE after a call). The checker reads the
app's SERVERSLOG (BRIDGE*, MEM, APPLY lines and the list's rows), serves the model, restarts the
engine and checks that the attachments come back by themselves. Last, an optional interactive
phase for the Token file's ASL button: lines in AROS_OUT/ui-cmds (click X Y, type TEXT, key KEY,
shot NAME, done) are carried out on the bench's display; it ends at "done" or after UI_WAIT seconds.
PASS/FAIL and OBS lines."""
import json
import os
import re
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

CERTS = os.environ["CERTS"]
NTOKEN = open(os.path.join(CERTS, "ntoken")).read().strip()
NWRONG = open(os.path.join(CERTS, "nwrong")).read().strip()
SHOTS = os.path.abspath(os.path.join(ac.OUT, "..", ".."))
UI_WAIT = int(os.environ.get("UI_WAIT", "0"))
CODE = ("const a = await tools.arda.arda_sysinfo({}); const b = await tools.aros.list_volumes({}); "
        "const c = await tools.late.list_volumes({}); return {a, b, c};")


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def notes(what, name=None, text=None):
    return [l for l in read("servers.log").splitlines()
            if l.startswith(what + " ") and (name is None or l.split(" ")[1] == name) and (text is None or text in l)]


def latest_rows():
    blocks = re.split(r"^SERVERS \d+ .*\n", read("servers.log"), flags=re.M)
    if len(blocks) < 2:
        return []
    return [tuple(c.strip() for c in l.split(" | ")) for l in blocks[-1].splitlines() if l.count(" | ") == 4]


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


def xenv():
    for line in subprocess.run(["ps", "-C", "Xvfb", "-o", "args="], capture_output=True, text=True).stdout.splitlines():
        toks = line.split()
        disp = next((t for t in toks if t.startswith(":") and t[1:].isdigit()), None)
        if disp:
            auth = toks[toks.index("-auth") + 1] if "-auth" in toks else None
            return dict(os.environ, DISPLAY=disp, **({"XAUTHORITY": auth} if auth else {}))
    return dict(os.environ)


def xdo(*args):
    r = subprocess.run(["xdotool", *args], env=xenv(), capture_output=True, text=True, timeout=10)
    return r.returncode == 0


def ui_phase():
    """Drives the display from AROS_OUT/ui-cmds, written while the run lasts."""
    path, done, end = os.path.join(ac.OUT, "ui-cmds"), 0, time.monotonic() + UI_WAIT
    ac.obs("ui phase", f"{UI_WAIT} s; screenshot {SHOTS}/o8b-ui-0.png from {ac.screenshot(os.path.join(SHOTS, 'o8b-ui-0.png'))}")
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "app-exit.txt")):
        lines = read("ui-cmds").splitlines()
        for line in lines[done:]:
            cmd, _, rest = line.partition(" ")
            if cmd == "click":
                x, y = rest.split()
                ok = xdo("mousemove", x, y, "click", "1")
            elif cmd == "type":
                ok = xdo("type", "--delay", "60", rest)
            elif cmd == "key":
                ok = xdo("key", rest)
            elif cmd == "shot":
                ok = ac.screenshot(os.path.join(SHOTS, rest + ".png"))
            elif cmd == "done":
                ac.obs("ui", "done")
                return
            else:
                ok = False
            ac.obs("ui", f"{line} -> {ok}")
        done = len(lines)
        time.sleep(0.3)


def main():
    llm = ac.FakeLLM(18100, log=os.path.join(SHOTS, "o8b-llm.jsonl")).start()
    llm.code = CODE
    # 1. the managed file applied: three servers bridged at once, one refused alone, late waiting
    wait(lambda: notes("BRIDGE", "arda", "attached") and notes("BRIDGE", "aros", "attached")
         and notes("BRIDGESERVER", "wrong", "stopped") and notes("BRIDGE", "late", "waiting"), 150)
    for l in notes("APPLY") + notes("APPLYREFUSED") + notes("MEM") + notes("BRIDGEFAILED"):
        ac.obs("note", l)
    ac.check("arda bridged (ardamcp on AROS's loopback, plaintext lab) and attached", bool(notes("BRIDGE", "arda", "attached")),
             notes("BRIDGE", "arda"))
    ac.check("aros bridged (TLS verified with BRIDGECA, its own token) and attached", bool(notes("BRIDGE", "aros", "attached")),
             notes("BRIDGE", "aros") + notes("BRIDGESERVER", "aros"))
    ac.check("wrong: its server refused its token (401), stopped, never attached", bool(notes("BRIDGESERVER", "wrong", "401"))
             and not notes("BRIDGE", "wrong", "attached"), notes("BRIDGESERVER", "wrong") + notes("BRIDGE", "wrong"))
    ac.check("late: waiting for its server (unreachable)", bool(notes("BRIDGE", "late", "unreachable")), notes("BRIDGE", "late"))
    # 2. late's server comes: late attaches alone
    open(os.path.join(ac.OUT, "start-late"), "w").close()
    ok = wait(lambda: notes("BRIDGE", "late", "attached"), 60)
    ac.check("late attached once its server came", bool(ok), notes("BRIDGE", "late")[-3:])
    # 3. the model: the engine offers what is attached; one turn calls three bridged servers
    wait(lambda: llm.requests, 60)
    # every request to the model (a title request may come first): the offer is in the system text
    sysp = "\n".join(r.get("system") or "" for r in llm.requests)
    names = ("arda", "aros", "late", "wrong")
    lines = sorted({l.strip()[:160] for l in sysp.splitlines() if any(f"{n} (" in l or f"tools.{n}" in l for n in names)})[:10]
    ac.obs("the engine's offer", lines)
    with open(os.path.join(SHOTS, "o8b-system.txt"), "w") as f:
        f.write(sysp)
    ac.obs("requests to the model", f"{len(llm.requests)}; system text {len(sysp)} bytes")
    offered = lambda n: f"{n} (" in sysp or f"tools.{n}." in sysp  # noqa: E731
    ac.check("the engine offers arda, aros and late, each under its name", all(offered(n) for n in ("arda", "aros", "late")), lines)
    ac.check("wrong not offered", not offered("wrong"), lines)
    ok = wait(lambda: len([l for l in notes("BRIDGECALL") if ": ok " in l]) >= 3, 90)
    calls = notes("BRIDGECALL")
    ac.obs("the bridge's calls", calls)
    ac.check("three calls answered, one through each server (arda, aros, late)",
             all(any(l.startswith(f"BRIDGECALL {n} ") and ": ok " in l for l in calls) for n in ("arda", "aros", "late")), calls)
    texts, end = [], time.monotonic() + 30
    while time.monotonic() < end:
        st, b = ac.api("GET", "/api/session?location%5Bdirectory%5D=" + __import__("urllib.parse").parse.quote(ac.DIR, safe=""))
        texts = []
        for s in (b or {}).get("data") or []:
            st, m2 = ac.api("GET", f"/api/session/{s['id']}/message")
            texts.append(json.dumps([p["state"] for p in ac.tool_parts((m2 or {}).get("data") or [])]))
        if any("completed" in t for t in texts):
            break
        time.sleep(1)
    hit = next((t for t in texts if "completed" in t), "")
    ac.obs("the tool call in the engine's session", hit[:700])
    ac.check("the engine's tool call completed with the three answers", bool(hit) and "ram" in hit.lower() and "arda" in hit.lower(), hit[:300])
    time.sleep(3)
    ac.obs("screenshot, the call", f"{SHOTS}/o8b-call.png from {ac.screenshot(os.path.join(SHOTS, 'o8b-call.png'))}")
    # 4. MCPREMOVE late after its call: only late goes
    ok = wait(lambda: notes("BRIDGEREMOVED", "late"), 30)
    ac.check("late removed (MCPREMOVE after its call); the managed file without it",
             bool(ok) and "late\t" not in read("mcp-servers") and "arda\thttp://127.0.0.1:8780/mcp\t\tmanual\tbridge" in read("mcp-servers"),
             notes("REMOVE") + notes("BRIDGEREMOVED"))
    rows = wait(lambda: (lambda r: r if r and not any(x[3] == "late" for x in r) else None)(latest_rows()), 15) or latest_rows()
    for r in rows:
        ac.obs("row", " | ".join(r))
    ac.check("rows: arda and aros Bridge, Bridge, Connected; wrong Error; late gone",
             ("Bridge", "Bridge", "Connected", "arda", "http://127.0.0.1:8780/mcp") in rows
             and ("Bridge", "Bridge", "Connected", "aros", "https://127.0.0.1:8443/mcp") in rows
             and any(x[2] == "Error" and x[3] == "wrong" for x in rows) and not any(x[3] == "late" for x in rows), rows)
    ac.obs("screenshot, the list", f"{SHOTS}/o8b-servers.png from {ac.screenshot(os.path.join(SHOTS, 'o8b-servers.png'))}")
    # 5. the engine restarts: the attachments come back by themselves; wrong stays refused
    nl = len(notes("BRIDGE", "late"))
    na, nb, nw = len(notes("BRIDGE", "arda", "attached")), len(notes("BRIDGE", "aros", "attached")), len(notes("BRIDGESERVER", "wrong", "401"))
    open(os.path.join(ac.OUT, "engine-restart"), "w").close()
    wait(lambda: os.path.exists(os.path.join(ac.OUT, "engine-restarted")), 60)
    ac.check("the engine restarted", os.path.exists(os.path.join(ac.OUT, "engine-restarted")))
    ok = wait(lambda: len(notes("BRIDGE", "arda", "attached")) > na and len(notes("BRIDGE", "aros", "attached")) > nb, 60)
    ac.check("arda and aros attached again by themselves after the engine's restart", bool(ok), notes("BRIDGE", "arda")[-3:] + notes("BRIDGE", "aros")[-3:])
    time.sleep(5)
    ac.check("wrong not retried; late not back; nothing re-applied", len(notes("BRIDGESERVER", "wrong", "401")) == nw
             and len(notes("BRIDGE", "late")) == nl
             and len(notes("APPLY")) == 4, notes("APPLY") + notes("BRIDGESERVER", "wrong"))
    # 6. the Token file's ASL button (interactive, optional)
    if UI_WAIT:
        ui_phase()
    # 7. the end
    wait(lambda: os.path.exists(os.path.join(ac.OUT, "app-exit.txt")), 300, 1)
    out = read("app.out")
    ac.check("the app ended by itself (SECS) with its summary and an rc", " desktop: " in out and re.search(r"^rc \d+", out, re.M) is not None, out[-200:])
    ac.check("the bridge ended with the app", bool(notes("BRIDGEEND")), notes("BRIDGEEND"))
    for l in notes("MEM") + notes("BRIDGEEND"):
        ac.obs("note", l)
    endl = next((x for x in read("servers.log").splitlines() if x.startswith("SERVERS_END ")), "")
    mm = re.search(r"rebuilds (\d+) redraws (\d+) longest_ticks (\d+)", endl)
    ac.obs("list rebuilds", endl or "-")
    ac.check("every rebuild of the list within 2 DateStamp ticks (40 ms)", bool(mm) and int(mm.group(3)) <= 2, endl or "-")
    leaks = [f for f in os.listdir(ac.OUT) if not os.path.isdir(os.path.join(ac.OUT, f)) and f != "serve.log"
             and any(t in read(f) for t in (NTOKEN, NWRONG, ac.PW))]
    ac.check("no token and no password in anything written on AROS (logs, the managed file, the app's output)", not leaks, leaks)
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(main())
