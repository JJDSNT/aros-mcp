#!/usr/bin/env python3
"""ISSUE-0024 O8(a) demonstration (tests/aros/ocarda.script): ARDA's read-only diagnostics called by
the OpenCode engine through the patched app's managed server "arda" (plaintext, lab, typed by hand).
Run by run_aros_host.sh with CHECK=app_arda_demo.py, AROS_HOST_TAP=1.

The host serves the model (the fake calls tools.arda.arda_sysinfo), takes a screenshot of the
transcript with the result, then opens the app's Status window (a click on its Status button, by
xdotool on the bench's own X display) and takes a screenshot of the MCP servers list. Demonstration:
a few checks, not O8(a)'s bench."""
import json
import os
import signal
import subprocess
import sys
import time
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

LOC = "location%5Bdirectory%5D=" + urllib.parse.quote(ac.DIR, safe="")
SHOTS = os.path.abspath(os.path.join(ac.OUT, "..", ".."))


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def engine():
    st, b = ac.api("GET", f"/api/mcp?{LOC}")
    d = (b or {}).get("data") if isinstance(b, dict) else b
    return {v.get("name"): (v.get("status") or {}).get("status") for v in (d if isinstance(d, list) else [])}


def display():
    for line in subprocess.run(["ps", "-C", "Xvfb", "-o", "args="], capture_output=True, text=True).stdout.splitlines():
        toks = line.split()
        disp = next((t for t in toks if t.startswith(":") and t[1:].isdigit()), None)
        auth = toks[toks.index("-auth") + 1] if "-auth" in toks else None
        if disp:
            return disp, auth
    return None, None


def click(x, y):
    disp, auth = display()
    env = dict(os.environ, DISPLAY=disp or "", **({"XAUTHORITY": auth} if auth else {}))
    r = subprocess.run(["xdotool", "mousemove", str(x), str(y), "click", "1"], env=env, capture_output=True, text=True, timeout=10)
    return r.returncode == 0


def main():
    llm = ac.FakeLLM(18100).start()
    llm.code = "return await tools.arda.arda_sysinfo({})"
    end = time.monotonic() + 90
    while time.monotonic() < end and engine().get("arda") != "connected":
        time.sleep(1)
    m = engine()
    ac.obs("engine's servers", m)
    ac.check("arda (ardamcp, http lab entry typed by hand) on the engine and connected", m.get("arda") == "connected", m)
    # the call: the engine's session holds ARDA's answer
    texts, end = [], time.monotonic() + 90
    while time.monotonic() < end:
        st, b = ac.api("GET", f"/api/session?{LOC}")
        sess = (b or {}).get("data") or []
        texts = []
        for s in sess if isinstance(sess, list) else []:
            st, m2 = ac.api("GET", f"/api/session/{s['id']}/message")
            texts.append(json.dumps([p["state"] for p in ac.tool_parts((m2 or {}).get("data") or [])]))
        if any("arda" in t.lower() and ("cpu" in t.lower() or "version" in t.lower()) for t in texts):
            break
        time.sleep(1)
    hit = next((t for t in texts if "arda" in t.lower()), "")
    ac.obs("the tool call in the engine's session", hit[:600])
    ac.check("the engine called arda_sysinfo through ardamcp and got ARDA's answer", bool(hit) and "error" not in hit[:200].lower(), hit[:200])
    time.sleep(4)                                   # the reply drawn in the transcript
    ac.obs("screenshot, the call", f"{SHOTS}/arda-call.png from {ac.screenshot(os.path.join(SHOTS, 'arda-call.png'))}")
    ok = click(228, 565)                            # the main window's Status button (800x600 hosted screen)
    time.sleep(6)                                   # the window opens and refreshes the MCP list
    ac.obs("screenshot, the list", f"{SHOTS}/arda-servers.png from {ac.screenshot(os.path.join(SHOTS, 'arda-servers.png'))} (click {ok})")
    rows = [l for l in read("servers.log").splitlines() if l.count(" | ") == 4 and "arda" in l]
    ac.obs("arda's row in the list", rows[-1:] if rows else "-")
    ac.check("arda's row: Engine, Direct, Connected, its http URL",
             any(r.startswith("Engine | Direct | Connected | arda | http://192.168.166.2:8780/mcp") for r in rows), rows[-1:])
    reqs = llm.requests
    ac.obs("model requests", len(reqs))
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(main())
