#!/usr/bin/env python3
"""ISSUE-0024 O8(a): the patched app manages servers on the engine, direct path (tests/aros/ocapp8.script).
Run by run_aros_host.sh with CHECK=app_manage_check.py, CERTS (authn.crt, ntoken, nwrong) and
NODE_EXTRA_CA_CERTS=$CERTS/authn.crt, AROS_HOST_TAP=1.

    app_manage_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

The app starts from a managed list ("lab": plaintext typed by hand, a wrong token; "gone"), adds the
discovered "AROS O8" (TLS, a token from a file) and removes "gone" (bench steps). The host reads the
engine's GET /api/mcp and the app's SERVERSLOG, then restarts the engine (run_aros_host.sh) and
checks that the app re-applies what the engine lost, once, and does not retry the server in error.
PASS/FAIL and OBS lines."""
import os
import re
import signal
import sys
import time
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

CERTS = os.environ["CERTS"]
LOC = "location%5Bdirectory%5D=" + urllib.parse.quote(ac.DIR, safe="")
NTOKEN = open(os.path.join(CERTS, "ntoken")).read().strip()
NWRONG = open(os.path.join(CERTS, "nwrong")).read().strip()
AROS = "https://192.168.166.2:8443/mcp"


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def notes(what, name=None):
    return [l for l in read("servers.log").splitlines()
            if l.startswith(what + " ") and (name is None or l.split(" ")[1] == name)]


def latest_rows():
    blocks = re.split(r"^SERVERS \d+ .*\n", read("servers.log"), flags=re.M)
    if len(blocks) < 2:
        return []
    return [tuple(c.strip() for c in l.split(" | ")) for l in blocks[-1].splitlines() if l.count(" | ") == 4]


def engine():
    st, b = ac.api("GET", f"/api/mcp?{LOC}")
    d = (b or {}).get("data") if isinstance(b, dict) else b
    out = {}
    for v in d if isinstance(d, list) else []:
        out[v.get("name")] = (v.get("status") or {}).get("status")
    return out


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


def main():
    # 1. first connection: the file applied, AROS O8 added from discovery, "gone" removed
    e = wait(lambda: (lambda m: m if m.get("AROS-O8") == "connected" and m.get("lab") in ("failed", "needs_auth")
                      and "gone" not in m and notes("REMOVE", "gone") else None)(engine()), 120)
    m = engine()
    ac.obs("engine's servers", m)
    ac.check("AROS O8 added from discovery and connected (TLS verified by the engine, the token from a file)",
             m.get("AROS-O8") == "connected", m)
    ac.check("lab (plaintext by hand, a wrong token) in error, as needs_auth or failed", m.get("lab") in ("failed", "needs_auth"), m)
    ac.check("gone applied, then removed (MCPREMOVE): not in the engine", "gone" not in m and notes("APPLY", "gone") and notes("REMOVE", "gone"),
             notes("APPLY", "gone") + notes("REMOVE", "gone"))
    ac.check("each applied once on the first connection", len(notes("APPLY", "lab")) == 1 and len(notes("APPLY", "AROS-O8")) == 1,
             notes("APPLY"))
    rows = wait(lambda: (lambda r: r if any(x[0] == "Engine+DNS-SD" for x in r) else None)(latest_rows()), 20) or latest_rows()
    for r in rows:
        ac.obs("row", " | ".join(r))
    ac.check("the added server and its announcement are one row (Engine+DNS-SD, the URL confirms it), Connected, Direct",
             ("Engine+DNS-SD", "Direct", "Connected", "AROS-O8 / AROS O8", AROS) in rows, rows)
    ac.check("lab's row: Engine, Direct, Error, its http URL", ("Engine", "Direct", "Error", "lab", "http://192.168.166.2:8791/mcp") in rows, rows)
    shot = os.path.join(ac.OUT, "..", "..", "o8-servers.png")
    ac.obs("screenshot", f"{os.path.abspath(shot)} from {ac.screenshot(shot)}")
    cfg = read("mcp-servers")
    ac.obs("the managed file", cfg.replace("\t", " | ").splitlines())
    ac.check("the managed file: lab and AROS-O8 (found, its token file by path), gone removed",
             "lab\thttp://192.168.166.2:8791/mcp\tC:nwrong\tmanual" in cfg and f"AROS-O8\t{AROS}\tC:ntoken\tfound" in cfg
             and "gone" not in cfg, cfg)
    # 2. the engine restarts: runtime servers are gone; the app re-applies what is missing, once
    n_conn = len(notes("CONNECTED"))
    open(os.path.join(ac.OUT, "engine-restart"), "w").close()
    wait(lambda: os.path.exists(os.path.join(ac.OUT, "engine-restarted")), 60)
    ac.check("the engine restarted", os.path.exists(os.path.join(ac.OUT, "engine-restarted")))
    m = wait(lambda: (lambda m: m if m.get("AROS-O8") == "connected" and m.get("lab") in ("failed", "needs_auth") else None)(engine()), 90)
    m = engine()
    ac.obs("engine's servers after the restart", m)
    ac.check("the app saw the engine come back (a new connection)", len(notes("CONNECTED")) == n_conn + 1, notes("CONNECTED"))
    ac.check("after the restart: AROS-O8 connected again, lab in error again, gone not back",
             m.get("AROS-O8") == "connected" and m.get("lab") in ("failed", "needs_auth") and "gone" not in m, m)
    time.sleep(15)
    ac.check("each re-applied exactly once (twice in all); the server in error not retried",
             len(notes("APPLY", "lab")) == 2 and len(notes("APPLY", "AROS-O8")) == 2 and len(notes("APPLY", "gone")) == 1, notes("APPLY"))
    # 3. the end: responsiveness, hygiene
    wait(lambda: os.path.exists(os.path.join(ac.OUT, "app-exit.txt")), 200, 1)
    out = read("app.out")
    ac.check("the app ended by itself (SECS) with its summary and an rc", " desktop: " in out and re.search(r"^rc \d+", out, re.M) is not None, out[-200:])
    endl = next((x for x in read("servers.log").splitlines() if x.startswith("SERVERS_END ")), "")
    mm = re.search(r"rebuilds (\d+) redraws (\d+) longest_ticks (\d+)", endl)
    ac.obs("list rebuilds", endl or "-")
    ac.check("every rebuild of the list within 2 DateStamp ticks (40 ms)", bool(mm) and int(mm.group(3)) <= 2, endl or "-")
    leaks = [f for f in os.listdir(ac.OUT) if not os.path.isdir(os.path.join(ac.OUT, f)) and f != "serve.log"
             and any(t in read(f) for t in (NTOKEN, NWRONG, ac.PW))]
    ac.check("no token and no password in anything written on AROS (logs, the managed file, the app's output)", not leaks, leaks)
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(main())
