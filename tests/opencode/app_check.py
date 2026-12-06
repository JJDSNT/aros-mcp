#!/usr/bin/env python3
"""OpenCode4Aros with patches/ (examples/opencode4aros) on hosted AROS: the port's own Zune app,
connected to the engine on the host, attaches the native AROS tools from its Status window
(AROSTOOLS) and the engine calls them. Run by run_aros_host.sh with CHECK=app_check.py.

    app_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Reads the bridge's event log (AROS_OUT/app-tools.log, AROSLOG), drives the engine with the local
fake model, takes a screenshot (AROS_OUT/ui-app.png). The endpoint has the production catalog:
list_volumes only. PASS/FAIL and OBS lines.
"""
import asyncio
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402  (reads BASE PASSWORD ENGINE_DIR AROS_OUT from argv)

ac.LOG = os.path.join(ac.OUT, "app-tools.log")
NAME = "aros"


async def main():
    llm = ac.FakeLLM(18100).start()
    a = ac.wait(120, ev="state", text="attached")
    ac.check("the OpenCode app attached the AROS tools from its Status window", a is not None,
             "; ".join(e.get("text", "") for e in ac.evs(ev="state"))[-300:])
    if not a:
        llm.stop()
        print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
        return 1
    try:
        with open(os.path.join(ac.OUT, "notest.txt"), encoding="latin-1") as f:
            nt = f.read().strip()
    except OSError:
        nt = ""
    ac.check("mcpserver refuses EXPOSE test_sleep without TEST (test tools never in a production catalog)",
             "test tools need TEST" in nt, nt[:120])
    cat = ac.evs(ev="catalog")
    ac.check("catalog frozen from the native endpoint", bool(cat), json.dumps(cat[-1:]))
    sid, items, reqs = await ac.run_call(llm, f"return await tools.{NAME}.list_volumes({{}})")
    ft = ac.final_text(items)
    sysp = reqs[0]["system"] if reqs else ""
    ac.check("catalog offered to the model: the production catalog, no test tool",
             f"{NAME} (1 tool" in sysp and "test_sleep" not in sysp, sysp[sysp.find(NAME) - 20:sysp.find(NAME) + 80] if NAME in sysp else "")
    ac.check("the engine called a native AROS tool through the app's bridge: AROS volumes in the session", "RAM Disk" in ft, ft[:160])
    e = ac.wait(10, ev="end")
    ac.check("the call ended answered, effect done", bool(e) and e.get("outcome") == "ok" and e.get("effect") == "done"
             and e.get("delivered") == 1, json.dumps(e))
    await asyncio.sleep(2)                         # the window shows the end
    shot = ac.screenshot(os.path.join(ac.OUT, "ui-app.png"))
    ac.obs("screenshot of the app", os.path.join(ac.OUT, "ui-app.png") + f" from {shot}" if shot else "none (no import or Xvfb)")
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
