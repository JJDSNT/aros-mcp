#!/usr/bin/env python3
"""ISSUE-0024 O7: the patched app's one "MCP servers" list on hosted AROS. Run by run_aros_host.sh
with CHECK=app_servers_check.py, AROS_HOST_TAP=1.

    app_servers_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

tests/aros/ocapp7.script: the host adds a runtime server "hostsrv" to the engine (its Authorization
header must never show), publishes an instance under the same name with its Avahi (a name clash:
shown, not resolved), lets the app attach its AROS tools and answer one call, withdraws the
instance, and reads every list the app logged (SERVERSLOG), plus a screenshot.

tests/aros/ocapp7nd.script with O7_PART=nodiscover: the app with NODISCOVER on a boot of its own.

A logged list is a header "SERVERS n rebuilds n redraws n longest_ticks n" and rows of five columns
"Source | Access | State | Name | URL"; "SERVERS_END ..." at the app's end. PASS/FAIL and OBS lines."""
import os
import re
import signal
import subprocess
import sys
import time
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

ac.LOG = os.path.join(ac.OUT, "app-tools.log")
LOC = "location%5Bdirectory%5D=" + urllib.parse.quote(ac.DIR, safe="")
SECRET = "o7-header-secret-0123456789"
AROS = "https://192.168.166.2:8443/mcp"
HOSTSRV = {"type": "remote", "url": "https://192.168.166.1:9/mcp", "oauth": False,
           "headers": {"Authorization": "Bearer " + SECRET}, "timeout": {"startup": 2000}}


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def lists(name="servers.log"):
    """Every list logged, complete ones only: [(header, [row, ...]), ...]; a row is a 5-tuple."""
    t = read(name)
    t = "\n".join(x for x in t.split("\n") if not x.startswith("SERVERS_END "))
    parts = re.split(r"^(SERVERS \d+ .*)\n", t, flags=re.M)[1:]
    out = []
    for k in range(0, len(parts) - 1, 2):
        rows = [tuple(c.strip() for c in l.split(" | ")) for l in parts[k + 1].split("\n") if l]
        out.append((parts[k], [r for r in rows if len(r) == 5]))
    if out and not t.endswith("\n"):
        out.pop()
    return out


def latest(name="servers.log"):
    ls = lists(name)
    return ls[-1][1] if ls else []


def wait_for(pred, timeout, name="servers.log"):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if pred(latest(name)):
            return True
        time.sleep(0.5)
    return pred(latest(name))


def rows(lst, name):
    return [r for r in lst if r[3].split(" [")[0] == name or name in r[3].split(" / ")]


def wait_file(name, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, name)):
        time.sleep(1)


def add_hostsrv():
    st, b = ac.api("PUT", f"/api/experimental/mcp/hostsrv?{LOC}", {"config": HOSTSRV})
    ac.check("a runtime server added to the engine (hostsrv, with an Authorization header)", st in (200, 201, 204), (st, str(b)[:120]))


def no_leaks():
    leaks = [f for f in os.listdir(ac.OUT) if not os.path.isdir(os.path.join(ac.OUT, f)) and f != "serve.log"
             and (SECRET in read(f) or ac.PW in read(f))]
    ac.check("no credential (the header's token, the engine's password) in anything written on AROS", not leaks, leaks)


def nodiscover():
    add_hostsrv()
    open(os.path.join(ac.OUT, "host-ready"), "w").close()
    wait_file("app2-exit.txt", 150)
    l2 = lists("servers2.log")
    ac.obs("NODISCOVER run, its last list", l2[-1:] if l2 else l2)
    ac.check("NODISCOVER: lists logged, none with a DNS-SD source", bool(l2) and not any("DNS-SD" in r[0] for _, lst in l2 for r in lst), l2[-1:])
    ac.check("  and the engine's row there", bool(l2) and any(r[0] == "Engine" and r[3] == "hostsrv" for r in l2[-1][1]), l2[-1:])
    out = read("app2.out")                  # no PROMPT and no session: its own summary says FAIL, rc 5
    ac.check("the app ended by itself (SECS) with its summary and an rc", " desktop: " in out and re.search(r"^rc \d+", out, re.M) is not None,
             out[-200:])
    no_leaks()


def servers():
    llm = ac.FakeLLM(18100).start()
    llm.code = "return await tools.aros.list_volumes({})"
    add_hostsrv()
    pub = subprocess.Popen(["avahi-publish", "-s", "--subtype", "_mcp._sub._agents._tcp", "hostsrv", "_agents._tcp", "9101",
                            "txtvers=1", "proto=mcp", "path=/mcp", "proto-ver=2025-11-25"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        open(os.path.join(ac.OUT, "host-ready"), "w").close()
        ok = wait_for(lambda l: rows(l, "AROS O7") and rows(l, "aros") and len(rows(l, "hostsrv")) == 2, 150)
        l = latest()
        for r in l:
            ac.obs("row", " | ".join(r))
        ac.check("all three origins in one list within 150 s", ok, l)
        time.sleep(2)                       # the list redrawn before the picture
        shot = os.path.join(ac.OUT, "..", "..", "o7-servers.png")
        ac.obs("screenshot", f"{os.path.abspath(shot)} from {ac.screenshot(shot)}")
        ac.check("the AROS endpoint: Source DNS-SD, Access unknown, State Available, its https URL by address",
                 ("DNS-SD", "-", "Available", "AROS O7", AROS) in l, rows(l, "AROS O7"))
        ac.check("the bridge's attachment (the engine does not list it): Source Bridge, Access Bridge, State Connected",
                 ("Bridge", "Bridge", "Connected", "aros", "http://127.0.0.1:8765/mcp") in l, rows(l, "aros"))
        hs = rows(l, "hostsrv")
        eng = [r for r in hs if r[0] == "Engine"]
        dis = [r for r in hs if r[0] == "DNS-SD"]
        ac.check("one name from two origins, endpoints not confirmed the same: two rows, both marked, not merged",
                 len(hs) == 2 and len(eng) == 1 and len(dis) == 1 and all(r[3] == "hostsrv [name clash]" for r in hs), hs)
        ac.check("  the engine's row: Access Direct, a state of the four, no URL (the engine gives none)",
                 bool(eng) and eng[0][1] == "Direct" and eng[0][2] in ("Connected", "Disconnected", "Error")
                 and eng[0][4] == "(the engine gives no URL)", eng)
        ac.check("  the discovered row: Available at its own https URL", bool(dis) and dis[0][2] == "Available"
                 and dis[0][4] == "https://192.168.166.1:9101/mcp", dis)
        pub.send_signal(signal.SIGTERM)
        pub.wait(10)
        gone = wait_for(lambda l: not [r for r in rows(l, "hostsrv") if r[0] == "DNS-SD"] and rows(l, "hostsrv"), 60)
        l = latest()
        ac.check("the instance withdrawn: its row gone, the clash cleared, the engine's row kept",
                 gone and rows(l, "hostsrv") and not any("[name clash]" in r[3] for r in l), l)
    finally:
        if pub.poll() is None:
            pub.send_signal(signal.SIGTERM)
    wait_file("app-exit.txt", 200)
    out = read("app.out")
    summary = next((x for x in out.splitlines() if " desktop: " in x), "")
    ac.obs("the app's summary line", summary[:300])
    m = re.search(r"aros tools (attached|not attached), (\d+) answered", summary)
    ac.check("the app as before: PASS, rc 0, the AROS tools attached and one call answered",
             summary.startswith("PASS") and "rc 0" in out and bool(m) and m.group(1) == "attached" and m.group(2) == "1", summary[:200])
    ac.obs("lists logged", len(lists()))
    endl = next((x for x in read("servers.log").splitlines() if x.startswith("SERVERS_END ")), "")
    m2 = re.search(r"rebuilds (\d+) redraws (\d+) longest_ticks (\d+)", endl)
    ac.obs("list rebuilds in the app's task (all of them, at the end)", endl or "-")
    ac.check("every rebuild of the list in the app's task within 2 DateStamp ticks (40 ms; the tick is 20 ms)",
             bool(m2) and int(m2.group(3)) <= 2, endl or "-")
    no_leaks()
    llm.stop()


def main():
    if os.environ.get("O7_PART") == "nodiscover":
        nodiscover()
    else:
        servers()
    ac.api("DELETE", f"/api/experimental/mcp/hostsrv?{LOC}")
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(main())
