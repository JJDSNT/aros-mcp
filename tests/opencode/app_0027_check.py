#!/usr/bin/env python3
"""ISSUE-0010 and ISSUE-0027 on hosted AROS (tests/aros/oc0027.script). Run by run_aros_host.sh with
CHECK=app_0027_check.py, CERTS (holding ntoken and nwrong), NODE_EXTRA_CA_CERTS=authn.crt,
AROS_HOST_TAP=1.

  1. The start policy shared by mcpserver and ardamcp (src/app/mcp_secopt):
     - plaintext off loopback refused without LABPLAIN (both programs), with the reason, rc 20;
     - plaintext on loopback started; off loopback with LABPLAIN started;
     - the authentication policy kept: a token over plaintext refused without PLAINAUTH (both),
       started with PLAINAUTH;
     - ardamcp plaintext with PUBLISH and no PLAIN: started, not announced (published 0).
  2. ardamcp with TLS, a Bearer token and PUBLISH "ARDA":
     - mcpdiscover (McpFind) finds it as https;
     - the app adds it from discovery with its token file; the engine connects (TLS verified);
     - the engine calls arda_sysinfo through it and gets ARDA's answer;
     - "ardawrong" (the same URL, a wrong token): refused, in error, applied once;
     - ardamcp at stop: TLS handshakes, bearer refusals counted;
     - no token or password in anything written on AROS.
PASS/FAIL and OBS lines."""
import asyncio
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
URL = "https://192.168.166.2:8443/mcp"
CALL = "return await (tools.ARDA ?? tools.arda).arda_sysinfo({})"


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
    return [tuple(c.strip() for c in l.split(" | ")) for l in blocks[-1].splitlines() if l.count(" | ") == 4] if len(blocks) > 1 else []


def engine():
    st, b = ac.api("GET", f"/api/mcp?{LOC}")
    d = (b or {}).get("data") if isinstance(b, dict) else b
    return {v.get("name"): (v.get("status") or {}).get("status") for v in (d if isinstance(d, list) else [])}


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


def policy():
    def rc(log):
        m = re.search(r"^rc (\d+)", read(log), re.M)
        return int(m.group(1)) if m else None
    for log in ("p1-ms-nolab.log", "p2-am-nolab.log", "p3-ms-tokplain.log", "p4-am-tokplain.log",
                "p5-ms-loop.log", "p6-ms-lab.log", "p7-am-labpub.log"):
        ac.obs(log, read(log).strip().splitlines()[-4:])
    off = "plaintext HTTP off loopback"
    ac.check("0010 mcpserver: plaintext off loopback (LISTEN 0.0.0.0) without LABPLAIN refused at start, rc 20",
             off in read("p1-ms-nolab.log") and rc("p1-ms-nolab.log") == 20, read("p1-ms-nolab.log")[-200:])
    ac.check("0010 ardamcp: the same refusal (the shared module)",
             off in read("p2-am-nolab.log") and rc("p2-am-nolab.log") == 20, read("p2-am-nolab.log")[-200:])
    tok = "a token is refused over plaintext"
    ac.check("ADR 015 kept, mcpserver: a token over plaintext (loopback) without PLAINAUTH refused, rc 20",
             tok in read("p3-ms-tokplain.log") and rc("p3-ms-tokplain.log") == 20, read("p3-ms-tokplain.log")[-200:])
    ac.check("0027 ardamcp: a token over plaintext without PLAINAUTH refused, rc 20",
             tok in read("p4-am-tokplain.log") and rc("p4-am-tokplain.log") == 20, read("p4-am-tokplain.log")[-200:])
    ac.check("0010 loopback plaintext still allowed: mcpserver started and stopped cleanly",
             "stopped rc 0" in read("p5-ms-loop.log"), read("p5-ms-loop.log")[-200:])
    p6 = read("p6-ms-lab.log")
    ac.check("0010 off loopback with LABPLAIN, a token with PLAINAUTH: started, the bearer active",
             "stopped rc 0" in p6 and "auth: bearer, refused 0" in p6, p6[-200:])
    p7 = read("p7-am-labpub.log")
    ac.check("0027 ardamcp plaintext (LABPLAIN) with PUBLISH and no PLAIN: started, not announced (published 0)",
             "tools on port 8781" in p7 and "published 0" in p7, p7[-200:])


async def main():
    llm = ac.FakeLLM(18100).start()
    try:
        policy()
        disc = read("disc.log")
        ac.obs("mcpdiscover", disc.strip().splitlines()[-4:])
        # run 1 (2026-12-07) expected a dotted address here; mcpdiscover prints the announced host
        # name (arosbox.local:8443) and the address after it: a check's error, corrected since
        ac.check("0027 ardamcp (TLS, token, PUBLISH ARDA) found by mcpdiscover as https",
                 re.search(r'"ARDA" https://\S+:8443/mcp', disc) is not None, disc[-300:])
        m = wait(lambda: (lambda m: m if m.get("ARDA") == "connected" and m.get("ardawrong") in ("failed", "needs_auth") else None)(engine()), 120)
        m = engine()
        ac.obs("engine's servers", m)
        ac.check("0027 ARDA added from discovery (its token file) and connected by the engine (TLS verified)",
                 m.get("ARDA") == "connected", m)
        ac.check("0027 ardawrong (the same endpoint, a wrong token): refused, in error", m.get("ardawrong") in ("failed", "needs_auth"), m)
        if m.get("ARDA") == "connected":
            sid, items, reqs = await ac.run_call(llm, CALL, timeout=60)
            parts = ac.tool_parts(items or [])
            st = str(parts[0]["state"]) if parts else ""
            ac.obs("the tool call", st[:500])
            ac.check("0027 the engine called arda_sysinfo through ardamcp (TLS, Bearer) and got ARDA's answer",
                     "completed" in st and ("cpu" in st.lower() or "aros" in st.lower()) and "error" not in st[:120].lower(), st[:300])
        rows = wait(lambda: (lambda r: r if any(x[3].startswith("ARDA") and x[0] == "Engine+DNS-SD" for x in r) else None)(latest_rows()), 20) or latest_rows()
        for r in rows:
            ac.obs("row", " | ".join(r))
        ac.check("0027 the list: ARDA as one row, Engine+DNS-SD, Direct, Connected, its https URL",
                 any(r[0] == "Engine+DNS-SD" and r[1] == "Direct" and r[2] == "Connected" and r[3].startswith("ARDA") and r[4] == URL for r in rows), rows)
        cfg = read("mcp-servers")
        ac.check("0027 the managed file: ARDA found, its token file by path, not the token",
                 f"ARDA\t{URL}\tC:ntoken\tfound" in cfg, cfg.replace("\t", " | "))
        shot = os.path.join(ac.OUT, "..", "..", "i0027-servers.png")
        ac.obs("screenshot", f"{os.path.abspath(shot)} from {ac.screenshot(shot)}")
        time.sleep(10)
        ac.check("0027 ardawrong applied once, not retried", len(notes("APPLY", "ardawrong")) == 1, notes("APPLY"))
        wait(lambda: os.path.exists(os.path.join(ac.OUT, "all-done")), 220, 1)
        am = read("ardamcp.log")
        ac.obs("ardamcp at stop", am.strip().splitlines()[-4:])
        mm = re.search(r"auth: bearer, refused (\d+)", am)
        hh = re.search(r"tls: handshakes (\d+), failed (\d+)", am)
        ac.check("0027 ardamcp at stop: TLS handshakes made, the wrong token's refusals counted",
                 bool(hh) and int(hh.group(1)) > 0 and bool(mm) and int(mm.group(1)) >= 1, am[-300:])
        out = read("app.out")
        ac.check("the app ended by itself (SECS) with an rc", re.search(r"^rc \d+", out, re.M) is not None, out[-200:])
        leaks = [f for f in os.listdir(ac.OUT) if not os.path.isdir(os.path.join(ac.OUT, f)) and f != "serve.log"
                 and any(t in read(f) for t in (NTOKEN, NWRONG, ac.PW))]
        ac.check("no token and no password in anything written on AROS", not leaks, leaks)
        return 1 if ac.results["fail"] else 0
    finally:
        print(f"{ac.results['pass']} passed, {ac.results['fail']} failed", flush=True)
        llm.stop()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(asyncio.run(main()))
