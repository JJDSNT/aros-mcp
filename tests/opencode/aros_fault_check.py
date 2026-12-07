#!/usr/bin/env python3
"""ISSUE-0029 on hosted AROS (tests/aros/ocfault.script): mcpattach's terminal failures, through
mcp.library and mcptls.library, after Ash's independent validation of 410340a. Run by
run_aros_host.sh with CHECK=aros_fault_check.py and CERTS (aros51_certs.py DIR plus nshort).

    aros_fault_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Each bridge runs in the foreground of its step, which records mcpattach's return code:
  - paired first (PAIR, TOKENFILE), the session token kept for the others;
  - a native token mcp.library refuses (too short): stopped at once, the reason named, nothing sent
    (mcpserver's refused count unchanged), RC 10 (Ash: "hangs until SECONDS runs out, refused 0");
  - a well-formed wrong native token: the endpoint's 401, stopped, not retried, RC 10;
  - a wrong native authority: stopped at the first listing, the verification failure named, RC 10
    (Ash: "retries with backoff from 500 to 8000 ms, the note says only (tls)");
  - the engine's 401 (an expired session token): stopped, RC 10 (Ash: "exit code 0 after the 401");
  - an ordinary run ended with quit: RC 0;
  - no credential in any log or output written on AROS.
PASS/FAIL and OBS lines."""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402  (reads BASE PASSWORD ENGINE_DIR AROS_OUT from argv)
import aros_auth_check as aa  # noqa: E402  (step, rd, Bridge, session_token)

CERTS = os.environ["CERTS"]
OUT = ac.OUT
check, obs = ac.check, ac.obs
ENGINE = "http://192.168.166.1:4096"
NTOKEN, NWRONG = aa.NTOKEN, aa.NWRONG
SECRETS = {ac.PW, NTOKEN, NWRONG}


def attach(name, extra, ca="C:authn.crt"):
    """One mcpattach in the step's foreground; its return code goes to NAME.rc. FailAt 21 first: with
    the default (10), a return code of 10 would end the step script before the Echo."""
    return ["FailAt 21", f"C:mcpattach >SYS:out/{name}.out ENGINE {ENGINE} NAME {name} TOOLS list_volumes NPORT 8443 NATIVECA {ca} "
            f"ERA auto NOGUI LOG SYS:out/{name}.log CMD SYS:out/{name}.cmd {extra}",
            f"Echo >SYS:out/{name}.rc \"rc $RC\""]


def rc_of(name, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        m = re.search(r"rc (\d+)", aa.rd(name + ".rc"))
        if m:
            return int(m.group(1)), timeout - (end - time.monotonic())
        time.sleep(0.3)
    return None, timeout


def notes(name):
    ac.LOG = os.path.join(OUT, name + ".log")
    return [e.get("text", "") for e in ac.evs(ev="note")]


def refused_now():
    """mcpserver prints its counters only at stop; the bridge's own log says what reached it."""
    m = re.findall(r"auth: bearer, refused (\d+)", aa.rd("n8443.log"))
    return int(m[-1]) if m else None


def main():
    st, b = ac.api("POST", "/api/pair")
    code = ((b or {}).get("data") or b or {}).get("code")
    SECRETS.add(code or "")
    check("a pairing code minted on the engine side", bool(code))
    aa.step(attach("paired", f"PAIR {code} TOKENFILE SYS:out/session NATIVETOKEN C:ntoken SECONDS 600"))
    br = aa.Bridge("paired")
    ok = br.wait(aa.up, 120)
    check("paired and attached (the reference run)", ok, br.texts()[-3:] + [aa.rd("paired.out")[:160]])
    SECRETS.add(aa.rd("session").strip())
    check("  stopped on quit", br.quit())
    rc, _ = rc_of("paired", 30)
    check("  an ordinary end (quit): RC 0", rc == 0, rc)

    # 1. a token the library refuses: nothing is sent
    aa.step(attach("short", "TOKENFILE SYS:out/session NATIVETOKEN C:nshort SECONDS 120"))
    rc, dt = rc_of("short", 60)
    br = aa.Bridge("short")
    obs("short native token: notes and states", notes("short")[-1:] + br.texts()[-3:])
    check("a native token mcp.library refuses: ended by itself within 20 s, RC 10",
          rc == 10 and dt < 20, f"rc {rc} after {dt:.1f} s")
    check("  the reason named (no native call can be made: invalid token), not retried",
          any("no native call can be made" in t and "invalid token" in t for t in notes("short"))
          and any("not retried" in t for t in br.texts()) and not any("retrying" in t for t in br.texts()), br.texts()[-3:])

    # 2. a well-formed wrong token: the endpoint refuses it
    aa.step(attach("nwrong", "TOKENFILE SYS:out/session NATIVETOKEN C:nwrong SECONDS 120"))
    rc, dt = rc_of("nwrong", 60)
    br = aa.Bridge("nwrong")
    check("a wrong native token: refused by mcpserver (401), stopped, not retried, RC 10",
          rc == 10 and dt < 20 and any("refused its token" in t for t in br.texts()) and "connecting" not in br.texts(),
          f"rc {rc} after {dt:.1f} s; {br.texts()[-2:]}")

    # 3. a wrong authority: a verification failure
    aa.step(attach("wrongca", "TOKENFILE SYS:out/session NATIVETOKEN C:ntoken SECONDS 120", ca="C:wrong.crt"))
    rc, dt = rc_of("wrongca", 60)
    br = aa.Bridge("wrongca")
    obs("wrong authority: notes and states", notes("wrongca")[-1:] + br.texts()[-3:])
    check("a wrong native authority: stopped at the first listing, RC 10",
          rc == 10 and dt < 20 and br.texts().count("listing the native tools") == 1 and not any("retrying" in t for t in br.texts()),
          f"rc {rc} after {dt:.1f} s; {br.texts()}")
    check("  the verification failure named with mbedTLS's reason",
          any("certificate failed verification" in t and "tls:" in t for t in notes("wrongca")), notes("wrongca")[-1:])

    # 4. the engine's 401
    expired = aa.session_token(ac.PW, int(time.time()) - 60)
    SECRETS.add(expired)
    with open(os.path.join(OUT, "expired"), "w") as f:
        f.write(expired + "\n")
    aa.step(attach("expired", "TOKENFILE SYS:out/expired NATIVETOKEN C:ntoken SECONDS 120"))
    rc, dt = rc_of("expired", 60)
    br = aa.Bridge("expired")
    check("the engine refuses the session token (HTTP 401): stopped, not retried, RC 10",
          rc == 10 and any("HTTP 401" in t and "not retried" in t for t in br.texts()), f"rc {rc}; {br.texts()[-2:]}")

    open(os.path.join(OUT, "bridges-done"), "w").close()
    aa.wait_file("all-done", 60)
    c = refused_now()
    obs("mcpserver 8443 at stop", aa.rd("n8443.log").strip().splitlines()[-3:])
    check("mcpserver counted one refusal: the wrong token's, none for the short one (never sent)", c == 1, c)
    skip = {"session", "expired", "cur.script", "next.script", "next.tmp", "serve.log", "step-done"}
    secrets = [x for x in SECRETS if x and len(x) >= 6]
    leaks = []
    for fn in sorted(os.listdir(OUT)):
        if fn in skip or os.path.isdir(os.path.join(OUT, fn)):
            continue
        body = aa.rd(fn)
        leaks += [(fn, x[:5] + "...") for x in secrets if x in body]
    check(f"no credential ({len(secrets)}) in any log or output written on AROS", not leaks, leaks[:4])
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    try:
        rc = main()
    finally:                        # the AROS script waits for it: never leave it looping
        if os.path.isdir(OUT):
            open(os.path.join(OUT, "bridges-done"), "w").close()
    sys.exit(rc)
