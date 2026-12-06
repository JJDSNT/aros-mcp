#!/usr/bin/env python3
"""OpenCode O5.1: the patched OpenCode4Aros app unattended on hosted AROS (tests/aros/ocapphl.script).
Run by run_aros_host.sh with CHECK=app_headless_check.py.

    app_headless_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

The host only serves the model (the local fake, which calls tools.aros.list_volumes) and reads: the
app's own summary line (AROS_OUT/app.out), its bridge's event log (AROS_OUT/app-tools.log), the
engine's sessions, and the native endpoint's counters. PASS/FAIL and OBS lines.
"""
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

ac.LOG = os.path.join(ac.OUT, "app-tools.log")


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def main():
    llm = ac.FakeLLM(18100).start()
    llm.code = "return await tools.aros.list_volumes({})"
    a = ac.wait(150, ev="state", text="attached")
    ac.check("the app attached the AROS tools by itself (AROSTOOLS)", a is not None)
    end = time.monotonic() + 200
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "app-exit.txt")):
        time.sleep(1)
    out = read("app.out")
    summary = next((l for l in out.splitlines() if " desktop: " in l), "")
    ac.obs("the app's summary line", summary[:400])
    ac.check("the app ended by itself (SECS) with a PASS summary and rc 0", summary.startswith("PASS") and "rc 0" in out, out[-200:])
    m = re.search(r"aros tools (attached|not attached), (\d+) answered", summary)
    ac.check("its summary: the AROS tools attached, one AROS call answered", bool(m) and m.group(1) == "attached" and m.group(2) == "1",
             m.group(0) if m else "")
    reqs = llm.requests                    # the engine also asks the model for a session title
    sysp = next((r.get("system", "") for r in reqs if "aros (1 tool" in r.get("system", "")), "")
    users = json.dumps([r.get("last", "") for r in reqs])
    ac.check("the prompt was the app's own, sent after the tools were attached (the model saw them)",
             bool(sysp) and "List the AROS volumes." in users, f"{len(reqs)} requests")
    ends = ac.evs(ev="end")
    ac.check("the bridge: one call, answered, effect done", len(ends) == 1 and ends[0]["outcome"] == "ok" and
             ends[0]["effect"] == "done" and ends[0]["delivered"] == 1, json.dumps(ends))
    st, b = ac.api("GET", "/api/session")
    sess = (b or {}).get("data") or []
    texts = []
    for s in sess if isinstance(sess, list) else []:
        st, m2 = ac.api("GET", f"/api/session/{s['id']}/message")
        its = (m2 or {}).get("data") or []
        texts.append(json.dumps([p["state"] for p in ac.tool_parts(its)]))
    ac.check("the engine: the app's session holds the AROS volumes, from the session the app made",
             any("RAM Disk" in t for t in texts), f"{len(texts)} sessions")
    ac.check("the bridge stopped with the app", ac.evs(ev="state", text="stopped") != [])
    end = time.monotonic() + 30
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "all-done")):
        time.sleep(0.5)
    nat = read("native.log")
    ac.obs("native endpoint", " ".join(l for l in nat.splitlines() if l.startswith(("stopped", "eras"))))
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
