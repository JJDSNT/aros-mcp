#!/usr/bin/env python3
"""ADR 015 on hosted AROS (tests/aros/ocauth.script). Run by run_aros_host.sh with CHECK=aros_auth_check.py,
CERTS (the directory of aros51_certs.py, copied to C:) and NODE_EXTRA_CA_CERTS=$CERTS/authn.crt, so that
the engine trusts the AROS endpoint in direct mode.

    aros_auth_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

- mcpserver: a token over plaintext refused at start; mcpcall (mcp.library) with the right token, a
  wrong one, none, over TLS (mcptls.library); the lab plaintext endpoint with PLAINAUTH.
- direct mode: the engine connects to https://192.168.166.2:8443/mcp with Authorization: Bearer
  (oauth false), calls list_volumes; a wrong token gives needs_auth (HTTP 401).
- the bridge on AROS (mcpattach NOGUI): paired with a code minted here (PAIR, TOKENFILE), the native leg
  over TLS with NATIVETOKEN; a call through both legs; the stored token reused by a new bridge; the
  same code again refused; an expired session token refused (the bridge stops, not retried); a wrong
  native token refused.
- hygiene: no log or output written on AROS contains the password, a code, the session token or a
  native token (the token file itself and the step scripts excepted).
PASS/FAIL and OBS lines.
"""
import asyncio
import base64
import hashlib
import hmac
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402  (reads BASE PASSWORD ENGINE_DIR AROS_OUT from argv)
from fake_llm import FakeLLM  # noqa: E402

CERTS = os.environ["CERTS"]
OUT = ac.OUT
check, obs = ac.check, ac.obs
ENGINE = "http://192.168.166.1:4096"
LOC = "location%5Bdirectory%5D=" + __import__("urllib.parse").parse.quote(ac.DIR, safe="")
NTOKEN = open(os.path.join(CERTS, "ntoken")).read().strip()
NWRONG = open(os.path.join(CERTS, "nwrong")).read().strip()
SECRETS = {ac.PW, NTOKEN, NWRONG}
CODES = set()


def rd(name):
    try:
        with open(os.path.join(OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def wait_file(name, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if os.path.exists(os.path.join(OUT, name)):
            return True
        time.sleep(0.3)
    return False


def session_token(pw, exp):
    k = hmac.new(pw.encode(), b"opencode-session-v1", hashlib.sha256).digest()
    return f"{exp}." + base64.urlsafe_b64encode(hmac.new(k, str(exp).encode(), hashlib.sha256).digest()).rstrip(b"=").decode()


def step(lines, timeout=60):
    """One AmigaDOS step on AROS: written to next.script, run by ocauth.script; waits until it ran."""
    done = os.path.join(OUT, "step-done")
    if os.path.exists(done):
        os.remove(done)
    tmp = os.path.join(OUT, "next.tmp")
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    os.rename(tmp, os.path.join(OUT, "next.script"))
    ok = wait_file("step-done", timeout)
    if not ok:
        check("the AROS script ran the step", False, lines[0][:80])
    return ok


def attach(name, extra, foreground=False, program="mcpattach", seconds=0):
    launch = f"C:{program} >SYS:out/{name}.out" if foreground else f"Run >SYS:out/{name}.out C:{program}"
    limit = f" SECONDS {seconds}" if seconds else ""
    command_file = "" if foreground else f" CMD SYS:out/{name}.cmd"
    return (f"{launch} ENGINE {ENGINE} NAME {name}{limit} TOOLS list_volumes NPORT 8443 NATIVECA C:authn.crt "
            f"ERA auto NOGUI LOG SYS:out/{name}.log{command_file} {extra}")


class Bridge:
    def __init__(self, name):
        self.name, self.log = name, os.path.join(OUT, name + ".log")

    def texts(self):
        ac.LOG = self.log
        return [e.get("text", "") for e in ac.evs(ev="state")]

    def wait(self, pred, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if any(pred(t) for t in self.texts()):
                return True
            time.sleep(0.3)
        return False

    def quit(self):
        cmd = os.path.join(OUT, self.name + ".cmd")
        with open(cmd + ".tmp", "w") as f:
            f.write("quit\n")
        os.rename(cmd + ".tmp", cmd)
        return self.wait(lambda t: t == "stopped", 40)


up = lambda t: t in ("connected", "attached")   # noqa: E731


async def call(llm, name):
    """The answer of list_volumes through the engine. The engine may offer an attachment's tools a
    moment after the bridge says attached: up to three sessions, 2 s apart, the attempts recorded."""
    t = ""
    for k in range(3):
        sid, items, _ = await ac.run_call(llm, f"return await tools.{name}.list_volumes({{}})")
        t = ac.final_text(items or [])
        if VOLS in t:
            break
        obs(f"call through {name}, attempt {k + 1}", t[:120])
        await asyncio.sleep(2)
    return t


VOLS = '"volumes":['


async def mcp_status(name):
    st, b = await ac.aapi("GET", f"/api/mcp?{LOC}")
    for s in (b or {}).get("data") or []:
        if s.get("name") == name:
            return s
    return {}


async def direct(llm, name, token):
    cfg = {"type": "remote", "url": "https://192.168.166.2:8443/mcp", "oauth": False, "protocol": "auto",
           "headers": {"Authorization": "Bearer " + token}, "timeout": {"startup": 30000}}
    await ac.aapi("PUT", f"/api/experimental/mcp/{name}?{LOC}", {"config": cfg})
    end, s = time.monotonic() + 60, {}
    while time.monotonic() < end:
        s = await mcp_status(name)
        if (s.get("status") or {}).get("status") in ("connected", "failed", "needs_auth"):
            break
        await asyncio.sleep(0.5)
    return (s.get("status") or {}).get("status"), json.dumps(s)[:240]


def counters(port):
    m = re.findall(r"auth: bearer, refused (\d+)", rd(f"n{port}.log"))
    return int(m[-1]) if m else None


async def main():
    llm = FakeLLM(18100).start()
    # 1-3: what the script did before aros-done
    check("mcpserver: a token over plaintext without PLAINAUTH refused at start", "refused over plaintext" in rd("plain.log"), rd("plain.log")[:160])
    check("mcpcall over TLS with the right token: the tool list", "list_volumes" in rd("call_ok.txt"), rd("call_ok.txt")[:160])
    for f, label in (("call_wrong.txt", "a wrong token"), ("call_none.txt", "no token")):
        check(f"mcpcall over TLS with {label}: refused (HTTP 401)", "refused the token (HTTP 401)" in rd(f), rd(f)[:160])
    check("mcpcall on the lab plaintext endpoint (PLAINAUTH) with the right token: the tool list", "list_volumes" in rd("call_plain.txt"), rd("call_plain.txt")[:160])

    # direct mode: the engine to the AROS endpoint
    s, d = await direct(llm, "arosdirect", NTOKEN)
    check("direct: the engine connected to mcpserver on AROS over TLS with Authorization: Bearer", s == "connected", d)
    if s == "connected":
        t = await call(llm, "arosdirect")
        check("direct: list_volumes answered from AROS", VOLS in t, t[:160])
    await ac.aapi("DELETE", f"/api/experimental/mcp/arosdirect?{LOC}")
    s, d = await direct(llm, "arosdirectbad", NWRONG)
    check("direct: a wrong token: needs_auth (HTTP 401), no OAuth", s == "needs_auth" and "401" in d, d)
    await ac.aapi("DELETE", f"/api/experimental/mcp/arosdirectbad?{LOC}")

    # the bridge on AROS, paired
    st, b = ac.api("POST", "/api/pair")
    code = ((b or {}).get("data") or b or {}).get("code")
    CODES.add(code or "")
    SECRETS.add(code or "")
    check("a pairing code minted on the engine side", bool(code))
    step([attach("paired", f"PAIR {code} TOKENFILE SYS:out/session NATIVETOKEN C:ntoken")])
    br = Bridge("paired")
    ok = br.wait(up, 120)
    check("AROS bridge paired (no password on AROS) and attached, native leg over TLS with its token", ok, br.texts()[-3:] + [rd("paired.out")[:160]])
    session = rd("session").strip()
    SECRETS.add(session)
    check("the session token was stored in TOKENFILE (EXP.SIG)", session.count(".") == 1 and session.split(".")[0].isdigit(), session[:11])
    if ok:
        t = await call(llm, "paired")
        check("a call through both legs answered", "Work" in t or VOLS in t, t[:160])
    check("  the bridge stopped on quit", br.quit())

    step([attach("reused", "TOKENFILE SYS:out/session NATIVETOKEN C:ntoken")])
    br = Bridge("reused")
    ok = br.wait(up, 120)
    check("a new AROS bridge with the stored token only: attached", ok, br.texts()[-3:] + [rd("reused.out")[:160]])
    if ok:
        t = await call(llm, "reused")
        check("  and a call answered", "Work" in t or VOLS in t, t[:160])
    check("  the bridge stopped on quit", br.quit())

    step([attach("again", f"PAIR {code} TOKENFILE SYS:out/again.tok NATIVETOKEN C:ntoken")])
    end = time.monotonic() + 60
    while time.monotonic() < end and "refused the code" not in rd("again.out"):
        time.sleep(0.5)
    check("the same code again: refused, the bridge did not start, no token stored",
          "refused the code" in rd("again.out") and not os.path.exists(os.path.join(OUT, "again.log")) and not os.path.exists(os.path.join(OUT, "again.tok")),
          rd("again.out")[:200])

    expired = session_token(ac.PW, int(time.time()) - 60)
    SECRETS.add(expired)
    with open(os.path.join(OUT, "expired"), "w") as f:
        f.write(expired + "\n")
    step([attach("expired", "TOKENFILE SYS:out/expired NATIVETOKEN C:ntoken")])
    br = Bridge("expired")
    ok = br.wait(lambda t: "HTTP 401" in t and "not retried" in t, 120) and br.wait(lambda t: t == "stopped", 30)
    check("an expired session token: HTTP 401, the AROS bridge stopped, one connection, not retried",
          ok and br.texts().count("connecting") == 1, br.texts()[-4:])

    step([attach("nwrong", f"TOKENFILE SYS:out/session NATIVETOKEN C:nwrong")])
    br = Bridge("nwrong")
    ok = br.wait(lambda t: "native endpoint refused its token" in t, 120) and br.wait(lambda t: t == "stopped", 30)
    check("a wrong native token: refused by mcpserver, the AROS bridge stopped without attaching, not retried",
          ok and "connecting" not in br.texts(), br.texts()[-4:])

    # ISSUE-0033: the direct command returns to its Shell on SECONDS.
    if os.environ.get("ATTACH_LIFETIME") == "1":
        _, paired = ac.api("POST", "/api/pair")
        code = ((paired or {}).get("data") or paired or {}).get("code")
        check("lifetime: a fresh pairing code is available", bool(code))
        if code:
            SECRETS.add(code)
            for name, options in (
                ("seconds_pair", f"PAIR {code} TOKENFILE SYS:out/lifetime.tok"),
                ("seconds_reuse", "TOKENFILE SYS:out/lifetime.tok"),
            ):
                step(["FailAt 21",
                      attach(name, f"{options} NATIVETOKEN C:ntoken", foreground=True, seconds=6),
                      f'Echo >SYS:out/{name}.finished "rc $RC"',
                      f'Echo "{name} returned to Shell"'])
                check(f"{name}: attached, then SECONDS returned success",
                      wait_file(f"{name}.finished", 40) and "rc 0" in rd(f"{name}.finished") and
                      any(up(t) for t in Bridge(name).texts()))
            lifetime_token = rd("lifetime.tok").strip()
            if lifetime_token:
                SECRETS.add(lifetime_token)
        if os.environ.get("ATTACH_TIMER_FAIL") == "1":
            name = "timer_open_failure"
            step(["FailAt 21", attach(name, "TOKENFILE SYS:out/session NATIVETOKEN C:ntoken",
                                      foreground=True, program="mcpattach-timer-fail"),
                  f'Echo >SYS:out/{name}.finished "rc $RC"',
                  f'Echo "{name} returned to Shell"'])
            check("timer OpenDevice failure exits with 20 before bridge start",
                  wait_file(f"{name}.finished", 40) and "rc 20" in rd(f"{name}.finished") and
                  "cannot open timer.device" in rd(f"{name}.out") and not rd(f"{name}.log"))
        shell = rd("bridge-shell.log")
        output = "\n".join([shell, *(rd(name) for name in (
            "paired.out", "again.out", "seconds_pair.out", "seconds_reuse.out", "timer_open_failure.out"
        ))])
        check("lifetime: the Shell reports no unreleased mcpattach signal",
              "seconds_pair returned to Shell" in shell and "seconds_reuse returned to Shell" in shell and
              not re.search(r"mcpattach.*returned with unfreed signal", output, re.I))

    if os.path.isdir(OUT):
        open(os.path.join(OUT, "bridges-done"), "w").close()
    wait_file("all-done", 60)
    c = counters(8443)
    obs("mcpserver 8443 at stop", rd("n8443.log").strip().splitlines()[-2:])
    check("mcpserver 8443 counted the refusals (mcpcall wrong and none, the engine's wrong token, the wrong native token)",
          c is not None and c >= 4, c)
    skip = {"session", "lifetime.tok", "expired", "again.tok", "cur.script", "next.script", "next.tmp", "serve.log", "step-done"}
    secrets = [x for x in SECRETS if x and len(x) >= 6]
    leaks = []
    for fn in sorted(os.listdir(OUT)):
        if fn in skip or os.path.isdir(os.path.join(OUT, fn)):
            continue
        body = rd(fn)
        leaks += [(fn, x[:5] + "...") for x in secrets if x in body]
    check(f"no credential ({len(secrets)}) in any log or output written on AROS", not leaks, leaks[:4])
    log = rd("serve.log")
    obs("engine log: codes in it", sum(1 for x in CODES if x and x in log))
    llm.stop()
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
