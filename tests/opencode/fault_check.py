#!/usr/bin/env python3
"""The bridge's terminal failures, after Ash's independent validation of 410340a (ISSUE-0029): each
is reported with its reason, a failure a retry cannot mend stops the bridge without retrying, and
ocabridge (as mcpattach) exits non-zero then.

    CHECK=fault_check.py POSIX_SERVER=build/posix_server POSIX_SERVER_TLS=build/posix_server_tls \
        run_bridge.sh OPENCODE build/oc4a/out/ocabridge build/posix_server

Cases:
  - a native token the library refuses (too short): nothing sent, stopped at once with the reason;
  - a well-formed wrong native token over TLS: the endpoint's 401 counted, stopped, not retried;
  - a wrong native authority: stopped at the first listing, the verification failure named;
  - a TLS handshake that fails without a verification result (TLS spoken to a plaintext endpoint):
    retried with backoff, the reason named;
  - the engine's 401 (a wrong password): stopped;
  - an ordinary end (OCA_SECONDS): exit status 0.
PASS/FAIL and OBS lines; exit status 1 on any FAIL."""
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import o51_check as o5  # noqa: E402  (bridge_check's argv: BASE, PW, DIR, BRIDGE, NATIVE)
from o51_check import Bridge, Native, cert, check, obs  # noqa: E402

TOKEN = "fault-right-token-0123456789"


def ended(b, timeout):
    """The bridge's exit status once it ended by itself within timeout, else None (then stopped)."""
    try:
        return b.p.wait(timeout)
    except subprocess.TimeoutExpired:
        b.stop(20)
        return None


def texts(b, ev):
    return [e.get("text", "") for e in b.evs(ev=ev)]


def has(b, ev, words):
    return any(all(w in t for w in words) for t in texts(b, ev))


def native_log(n):
    with open(n.log) as f:
        return f.read()


def main():
    work = o5.WORK
    short, right, wrong = (os.path.join(work, n) for n in ("short.tok", "right.tok", "wrong.tok"))
    open(short, "w").write("wrong\n")                   # under 16 characters: McpCallCreate refuses it
    open(right, "w").write(TOKEN + "\n")
    open(wrong, "w").write("fault-wrong-token-0123456789\n")
    crt, key = cert("fault")
    bad, _ = cert("faultother")

    # 1. a token the library refuses: Ash's "wrong NATIVETOKEN hangs" (nothing was ever sent)
    n = Native(18781, binary=o5.POSIX_TLS, env={"TLS_CERT": crt, "TLS_KEY": key, "TOKEN_FILE": right})
    t0 = time.monotonic()
    b = Bridge("fshort", native_port=18781, extra_env={"OCA_NATIVE_CA": crt, "OCA_NATIVE_TOKEN_FILE": short, "OCA_ERA": "auto"})
    rc = ended(b, 30)
    dt = time.monotonic() - t0
    obs("short token: notes and states", texts(b, "note")[-2:] + texts(b, "state")[-3:])
    check("a native token the library refuses: stopped by itself within 10 s, the reason named, not retried",
          rc is not None and dt < 10 and has(b, "note", ["no native call can be made", "invalid token"])
          and has(b, "state", ["stopped", "not retried"]) and not has(b, "state", ["retrying"]), f"rc {rc} after {dt:.1f} s")
    check("... exit status 10", rc == 10, rc)

    # 2. a well-formed wrong token over TLS: the endpoint refuses it (401), counted there
    t0 = time.monotonic()
    b = Bridge("fwrong", native_port=18781, extra_env={"OCA_NATIVE_CA": crt, "OCA_NATIVE_TOKEN_FILE": wrong, "OCA_ERA": "auto"})
    rc = ended(b, 30)
    dt = time.monotonic() - t0
    check("a wrong native token: HTTP 401, stopped within 10 s, not retried, exit status 10",
          rc == 10 and dt < 10 and has(b, "state", ["refused its token", "not retried"]) and not has(b, "state", ["retrying"]),
          f"rc {rc} after {dt:.1f} s; {texts(b, 'state')[-2:]}")

    # 3. a wrong native authority: a verification failure, which a retry cannot mend
    t0 = time.monotonic()
    b = Bridge("fca", native_port=18781, extra_env={"OCA_NATIVE_CA": bad, "OCA_NATIVE_TOKEN_FILE": right, "OCA_ERA": "auto"})
    rc = ended(b, 30)
    dt = time.monotonic() - t0
    obs("wrong authority: notes and states", texts(b, "note")[-1:] + texts(b, "state")[-2:])
    check("a wrong native authority: stopped at the first listing within 10 s, the verification failure named",
          rc is not None and dt < 10 and has(b, "note", ["tls:", "certificate failed verification"])
          and has(b, "state", ["certificate failed verification", "not retried"]) and not has(b, "state", ["retrying"]),
          f"rc {rc} after {dt:.1f} s")
    check("... exit status 10, one listing tried", rc == 10 and len([t for t in texts(b, "state") if t == "listing the native tools"]) == 1,
          texts(b, "state"))
    c = n.stop()
    log = native_log(n)
    tl = [l.strip() for l in log.splitlines() if l.startswith("tls handshakes") or l.startswith("loop rc")]
    obs("the TLS endpoint", f"{json.dumps(c)} {tl}")
    check("the endpoint counted the wrong token's refusal (auth_refused=1) and none for the short one",
          "auth_refused=1" in log, tl)

    # 4. a handshake that fails without a verification result: transient, retried, its reason named
    b = Bridge("ftls", extra_env={"OCA_NATIVE_CA": crt, "OCA_ERA": "auto", "OCA_SECONDS": "4"})
    rc = ended(b, 30)
    obs("TLS to a plaintext endpoint: notes", texts(b, "note")[-2:])
    check("a handshake failure without a verification result: retried with backoff, the reason named, not stopped",
          has(b, "note", ["tls:"]) and not has(b, "note", ["certificate failed verification"]) and has(b, "state", ["retrying in"])
          and not has(b, "state", ["stopped:"]), texts(b, "state")[-3:])
    check("... an ordinary end (OCA_SECONDS): exit status 0", rc == 0, rc)

    # 5. the engine's 401 (a wrong password)
    b = Bridge("fengine", extra_env={"OPENCODE_PASSWORD": "not-the-password"})
    rc = ended(b, 30)
    check("the engine refuses the credentials: stopped, not retried, exit status 10",
          rc == 10 and has(b, "state", ["HTTP 401", "not retried"]), f"rc {rc}; {texts(b, 'state')[-1:]}")

    # 6. an ordinary run that attaches, then ends
    b = Bridge("fok", extra_env={"OCA_SECONDS": "5"})
    att = b.wait(15, ev="state", text="attached")
    rc = ended(b, 30)
    check("an ordinary run: attached, then exit status 0", att is not None and rc == 0, rc)

    print(f"{o5.bc.results['pass']} passed, {o5.bc.results['fail']} failed", flush=True)
    return 1 if o5.bc.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
