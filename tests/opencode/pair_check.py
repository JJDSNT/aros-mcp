#!/usr/bin/env python3
"""pair_check.py OPENCODE BRIDGE POSIX_SERVER_TLS [WORKDIR] - ADR 015 end to end on the host: the bridge
paired with the engine (no server password on the bridge's side) and its native leg over TLS with a
Bearer token, against the pinned engine v2.4.5, which this script starts and restarts itself.

  - pairing: a good code (the token stored with mode 0600, a call answered through both legs);
    the same code again, a wrong code, a malformed code: refused, the bridge does not start;
  - the stored token reused by a new bridge (no code, no password);
  - reconnection: the engine restarted with the same password; the running bridge reconnects with its
    session token and calls are answered again;
  - expiry: a session token whose expiry has passed (made as the engine makes them, from the
    password, which this harness holds) is refused: the bridge stops at once, not retried;
  - invalidation: the engine restarted with another password; the running bridge's next attempt gets
    HTTP 401, it stops, says to pair again, and does not loop; a new pairing works again;
  - native leg: a wrong or missing Bearer token: refused by the endpoint, the bridge stops, not retried;
  - hygiene: no output of the bridge or the native endpoint contains the password, a code, the session
    token or the native token. The engine's own log is recorded (OBS), not asserted.
  - PAIR_EXPIRY=1: also waits out a code's 300 s and checks that it is then refused.

The engine's token form, read from its bundled source (v2.4.5): EXP.HMAC-SHA256(HMAC-SHA256(password,
"opencode-session-v1"), EXP) in base64url, EXP = issue time + 2 592 000 s (30 days), checked
statelessly: no revocation except a change of password. PASS/FAIL lines, OBS lines, "N passed, M failed".
"""
import base64
import hashlib
import hmac
import json
import os
import shutil
import socket
import stat
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "host"))
from fake_llm import FakeLLM  # noqa: E402

OPENCODE, BRIDGE, NATIVE_BIN = (os.path.abspath(a) for a in sys.argv[1:4])
W = os.path.abspath(sys.argv[4] if len(sys.argv) > 4 else "build/oc-pair")
EPORT, NPORT, LPORT = 4096, 18766, 18100
BASE = f"http://127.0.0.1:{EPORT}"
NAME = "paired"
results = {"pass": 0, "fail": 0}
SECRETS = set()          # every credential of the run, looked for in every output
CODES = set()            # the pairing codes among them
OUTPUTS = []             # (label, text)


def check(name, ok, detail=""):
    results["pass" if ok else "fail"] += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f": {str(detail)[:300]}" if detail and not ok else ""), flush=True)


def obs(name, detail):
    print(f"OBS  {name}: {detail}", flush=True)


def wait_port(port, up=True, timeout=30):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            if up:
                return True
        except OSError:
            if not up:
                return True
        time.sleep(0.1)
    return False


# ---- the engine ---------------------------------------------------------------------------------
shutil.rmtree(W, ignore_errors=True)
for d in ("home/config", "home/data", "home/cache", "home/state", "work", "certs", "cred"):
    os.makedirs(os.path.join(W, d))
DIR = os.path.join(W, "work")
with open(os.path.join(DIR, "opencode.json"), "w") as f:
    json.dump({"provider": {"fake": {"npm": "@ai-sdk/openai-compatible", "name": "Fake",
                                     "options": {"baseURL": f"http://127.0.0.1:{LPORT}/v1", "apiKey": "x"},
                                     "models": {"m": {"name": "m", "tool_call": True}}}}, "model": "fake/m"}, f)
engine = {"p": None, "pw": None, "n": 0}


def start_engine(pw):
    engine["n"] += 1
    engine["pw"] = pw
    SECRETS.add(pw)
    h = os.path.join(W, "home")
    env = dict(os.environ, HOME=h, XDG_CONFIG_HOME=h + "/config", XDG_DATA_HOME=h + "/data", XDG_CACHE_HOME=h + "/cache",
               XDG_STATE_HOME=h + "/state", OPENCODE_SERVER_PASSWORD=pw)
    log = open(os.path.join(W, f"serve{engine['n']}.log"), "w")
    engine["p"] = subprocess.Popen([OPENCODE, "serve", "--hostname", "127.0.0.1", "--port", str(EPORT), "--print-logs",
                                    "--log-level", "info"], cwd=DIR, env=env, stdout=log, stderr=subprocess.STDOUT)
    end = time.monotonic() + 40
    while time.monotonic() < end:
        if api("GET", "/api/info")[0] == 200:
            return True
        time.sleep(0.3)
    return False


def stop_engine():
    p = engine["p"]
    if p and p.poll() is None:
        p.terminate()
        try:
            p.wait(15)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
    wait_port(EPORT, up=False, timeout=10)


def api(method, path, body=None, pw=None, headers=None):
    pw = engine["pw"] if pw is None else pw
    h = {"authorization": "Basic " + base64.b64encode(f"opencode:{pw}".encode()).decode(), "content-type": "application/json"}
    h.update(headers or {})
    req = urllib.request.Request(BASE + path, method=method, headers=h, data=None if body is None else json.dumps(body).encode())
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            raw = r.read()
            return r.status, (json.loads(raw) if raw else None)
    except urllib.error.HTTPError as e:
        return e.code, None
    except (urllib.error.URLError, OSError, ValueError):
        return 0, None


def mint_code():
    st, b = api("POST", "/api/pair")
    code = ((b or {}).get("data") or b or {}).get("code")
    if code:
        SECRETS.add(code)
        CODES.add(code)
    return code


def session_token(pw, exp):
    """As the engine makes it (Qi with NU, v2.4.5)."""
    k = hmac.new(pw.encode(), b"opencode-session-v1", hashlib.sha256).digest()
    sig = base64.urlsafe_b64encode(hmac.new(k, str(exp).encode(), hashlib.sha256).digest()).rstrip(b"=").decode()
    return f"{exp}.{sig}"


# ---- the native endpoint: posix_server_tls with a Bearer token -------------------------------------
# PAIR_CERTS: a directory from tls_stub.make_set (the engine's venv has no cryptography module)
CD = os.environ.get("PAIR_CERTS") or os.path.join(W, "certs")
if not os.environ.get("PAIR_CERTS"):
    subprocess.run(["python3", "-c", "import sys; sys.path.insert(0, sys.argv[1]); from tls_stub import make_set; "
                    "make_set(sys.argv[2], ['localhost', '127.0.0.1'])", os.path.join(HERE, "..", "host"), CD], check=True)
certs = (os.path.join(CD, "good.crt"), os.path.join(CD, "good.key"))
CA = os.path.join(CD, "ca.crt")
NTOKEN = "ntok-" + os.urandom(16).hex()
SECRETS.add(NTOKEN)


def cred(name, value, mode=0o600):
    p = os.path.join(W, "cred", name)
    with open(p, "w") as f:
        f.write(value + "\n")
    os.chmod(p, mode)
    return p


NTF = cred("native", NTOKEN)
native_log = open(os.path.join(W, "native.log"), "w")
native = subprocess.Popen([NATIVE_BIN, str(NPORT), "600000"], stdout=subprocess.DEVNULL, stderr=native_log,
                          env=dict(os.environ, TOKEN_FILE=NTF, TLS_CERT=certs[0], TLS_KEY=certs[1]))
wait_port(NPORT)


# ---- the bridge -------------------------------------------------------------------------------------
class Bridge:
    def __init__(self, label, env):
        self.label = label
        base = dict(os.environ, OCA_TIMEOUT_MS="30000", OCA_NATIVE_CA=CA, OCA_NATIVE_NAME="localhost",
                    OCA_NATIVE_TOKEN_FILE=NTF, OCA_ERA="auto")
        base.pop("OPENCODE_PASSWORD", None)
        base.update(env)
        for k in [k for k, v in base.items() if v is None]:
            del base[k]
        self.events, self.err = [], []
        self.lock = threading.Lock()
        self.p = subprocess.Popen([BRIDGE, BASE, NAME, f"127.0.0.1:{NPORT}", "list_volumes,echo", DIR],
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=base, text=True)
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=lambda: self.err.extend(self.p.stderr), daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            try:
                e = json.loads(line)
            except ValueError:
                e = {"ev": "raw", "text": line.strip()}
            with self.lock:
                self.events.append(e)

    def texts(self):
        with self.lock:
            return [e.get("text", "") for e in self.events if e.get("ev") == "state"]

    def ev(self, **kw):
        with self.lock:
            return [e for e in self.events if all(e.get(k) == v for k, v in kw.items())]

    def wait_text(self, pred, timeout=20, after=0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            t = self.texts()[after:]
            if any(pred(x) for x in t):
                return True
            if self.p.poll() is not None:
                time.sleep(0.2)
                return any(pred(x) for x in self.texts()[after:])
            time.sleep(0.05)
        return False

    def wait_exit(self, timeout=20):
        try:
            return self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            return None

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(2)
            if self.wait_exit(20) is None:
                self.p.kill()
                self.p.wait()
        time.sleep(0.2)
        self.record()

    def record(self):
        with self.lock:
            OUTPUTS.append((self.label, json.dumps(self.events) + "".join(self.err)))


llm = FakeLLM(LPORT).start()


def call_ok(timeout=40):
    """A session whose model calls the bridge's list_volumes: True when the answer came back."""
    llm.code = f"return await tools.{NAME}.list_volumes({{}})"
    st, b = api("POST", "/api/session", {"title": "pair", "model": {"id": "m", "providerID": "fake"}, "location": {"directory": DIR}})
    if st != 200:
        return False
    sid = b["data"]["id"]
    api("POST", f"/api/session/{sid}/prompt", {"text": "Use the AROS tool."})
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        st, b = api("GET", f"/api/session/{sid}/message")
        its = (b or {}).get("data") or []
        if its and its[0].get("type") == "idle":
            for it in its:
                if it.get("type") == "assistant":
                    t = "".join(c.get("text", "") for c in it.get("content") or [] if c.get("type") == "text")
                    if t:
                        return "\"volumes\":[" in t and "Work" in t
            return False
        time.sleep(0.2)
    return False


connected = lambda t: t == "connected"   # noqa: E731
refused401 = lambda t: "HTTP 401" in t and "not retried" in t   # noqa: E731

try:
    PW1 = "pw1-" + os.urandom(10).hex()
    check("engine started (password 1)", start_engine(PW1))
    TF = os.path.join(W, "cred", "session")

    # 1. a good code
    code = mint_code()
    check("a pairing code minted on the engine side", bool(code))
    b = Bridge("pair-good", {"OCA_PAIR": code, "OCA_TOKEN_FILE": TF})
    ok = b.wait_text(connected, 30)
    check("good code: paired, the token stored, attached", ok and b.ev(ev="pair", ok=True, stored=True), b.texts()[-3:])
    st = os.stat(TF) if os.path.exists(TF) else None
    check("the session token file has mode 0600", st is not None and stat.S_IMODE(st.st_mode) == 0o600, oct(st.st_mode) if st else None)
    session = open(TF).read().strip() if st else ""
    SECRETS.add(session)
    check("the stored token is the engine's form EXP.SIG, about 30 days ahead",
          session.count(".") == 1 and session.split(".")[0].isdigit() and abs(int(session.split(".")[0]) - time.time() - 2592000) < 120,
          session[:12])
    check("a call through both legs (paired engine link, native Bearer over TLS) answered", call_ok())
    b.stop()

    # 2. the same code again; a wrong code; a malformed one
    for label, c, want in (("the same code again", code, "refused the code"), ("a wrong code", "Wr0ngCode-" + os.urandom(6).hex(), "refused the code"),
                           ("a malformed code", "a b", "malformed")):
        SECRETS.add(c)
        CODES.add(c)
        b = Bridge("pair-bad", {"OCA_PAIR": c, "OCA_TOKEN_FILE": os.path.join(W, "cred", "unused")})
        rc = b.wait_exit(30)
        e = b.ev(ev="pair", ok=False)
        b.record()
        check(f"{label}: refused ({want}), exit 3, never attached, no token file",
              rc == 3 and e and want in e[-1].get("why", "") and "connected" not in b.texts() and not os.path.exists(os.path.join(W, "cred", "unused")),
              (rc, e, b.texts()[-2:]))

    # 3. the stored token reused by a new bridge
    b = Bridge("reuse", {"OCA_TOKEN_FILE": TF})
    check("a new bridge with the stored token only (no code, no password): attached", b.wait_text(connected, 30), b.texts()[-3:])
    check("  and a call answered", call_ok())

    # 4. reconnection: the engine restarted with the same password, the bridge running
    stop_engine()
    n0 = len(b.texts())
    check("engine stopped: the bridge notices", b.wait_text(lambda t: t.startswith("disconnected") or t.startswith("not attached"), 20, n0), b.texts()[n0:])
    check("engine restarted, same password", start_engine(PW1))
    check("the running bridge reconnected with its session token (stateless: valid across a restart)", b.wait_text(connected, 40, n0), b.texts()[n0:][-4:])
    check("  and a call answered after the reconnection", call_ok())

    # 5. invalidation: another password; the running bridge must stop, not loop
    stop_engine()
    PW2 = "pw2-" + os.urandom(10).hex()
    n0 = len(b.texts())
    check("engine restarted with another password", start_engine(PW2))
    rc = b.wait_exit(40)
    t = b.texts()[n0:]
    check("the running bridge got HTTP 401, said to pair again and stopped (not retried)",
          rc is not None and any(refused401(x) and "pair again" in x for x in t), (rc, t[-4:]))
    k = max((i for i, x in enumerate(t) if refused401(x)), default=-1)
    check("  bounded: nothing attempted after the 401 (it is followed only by stopping)", k >= 0 and "connecting" not in t[k + 1:]
          and all(x.startswith("stop") for x in t[k + 1:]), t[-3:])
    b.record()
    b = Bridge("old-token", {"OCA_TOKEN_FILE": TF})
    rc = b.wait_exit(30)
    check("a new bridge with the old token: HTTP 401, stops at once, one connection", rc is not None and any(refused401(x) for x in b.texts())
          and b.texts().count("connecting") == 1, (rc, b.texts()[-3:]))
    b.record()

    # 6. expiry: a token of the current password whose expiry has passed
    expired = session_token(PW2, int(time.time()) - 60)
    SECRETS.add(expired)
    check("control: a fresh token made the same way is accepted by the engine",
          api("GET", "/api/info", pw=session_token(PW2, int(time.time()) + 600))[0] == 200)
    SECRETS.add(session_token(PW2, int(time.time()) + 600))
    check("the expired token is refused by the engine (401)", api("GET", "/api/info", pw=expired)[0] == 401)
    b = Bridge("expired", {"OCA_TOKEN_FILE": cred("expired", expired)})
    rc = b.wait_exit(30)
    check("a bridge with the expired token: HTTP 401, stops at once, not retried", rc is not None and any(refused401(x) for x in b.texts())
          and b.texts().count("connecting") == 1, (rc, b.texts()[-3:]))
    b.record()

    # 7. a new pairing after the password change works again
    code = mint_code()
    b = Bridge("repair", {"OCA_PAIR": code, "OCA_TOKEN_FILE": TF})
    check("pair again: a new code, attached", b.wait_text(connected, 30), b.texts()[-3:])
    SECRETS.add(open(TF).read().strip())
    check("  and a call answered", call_ok())
    b.stop()

    # 8. the native leg: a wrong token, none
    for label, env in (("a wrong native token", {"OCA_NATIVE_TOKEN_FILE": cred("nwrong", "nwrong-" + os.urandom(12).hex())}),
                       ("no native token", {"OCA_NATIVE_TOKEN_FILE": None})):
        b = Bridge("native-bad", {"OCA_TOKEN_FILE": TF, **env})
        rc = b.wait_exit(40)
        t = b.texts()
        check(f"{label}: the endpoint refused it (401), the bridge stopped without attaching, not retried",
              rc is not None and any("native endpoint refused its token" in x for x in t) and "connecting" not in t
              and t.count("listing the native tools") == 1, (rc, t[-3:]))
        b.record()

    # 9. optional: a code's expiry (300 s)
    if os.environ.get("PAIR_EXPIRY") == "1":
        code = mint_code()
        t0 = time.monotonic()
        while time.monotonic() - t0 < 305:
            time.sleep(30)
            print(f"     waiting out the code: {int(time.monotonic() - t0)} s of 305", flush=True)
        b = Bridge("code-expired", {"OCA_PAIR": code})
        rc = b.wait_exit(30)
        e = b.ev(ev="pair", ok=False)
        b.record()
        check("a code after its 300 s: refused, exit 3", rc == 3 and e and "refused the code" in e[-1].get("why", ""), (rc, e))
finally:
    stop_engine()
    native.terminate()
    try:
        native.wait(10)
    except subprocess.TimeoutExpired:
        native.kill()
    native_log.close()

nlog = open(os.path.join(W, "native.log")).read()
OUTPUTS.append(("native", nlog))
m = [x for x in nlog.splitlines() if "auth_refused" in x]
obs("native endpoint counters", m[-1] if m else nlog[-200:])
secrets = [s for s in SECRETS if s and len(s) >= 6]
leaks = [(lbl, s[:6] + "...") for lbl, out in OUTPUTS for s in secrets if s in out]
check(f"no credential ({len(secrets)}: passwords, codes, session and native tokens) in any output of the bridge or the native endpoint",
      not leaks, leaks[:4])
for n in range(1, engine["n"] + 1):
    log = open(os.path.join(W, f"serve{n}.log")).read()
    codes = sum(1 for s in secrets if s in CODES and s in log)
    others = sum(1 for s in secrets if s not in CODES and s in log)
    lines = [x for x in log.splitlines() if any(c in x for c in CODES if len(c) >= 6)]
    obs(f"engine log {n}: pairing codes in it {codes} (statuses {sorted({x.split('http.status=')[-1][:3] for x in lines})}), "
        f"other credentials {others}", "the engine logs only refused requests, with their URL, at info level: a used or wrong code")
    if others:
        check(f"engine log {n}: no password or session token", False)
print(f"{results['pass']} passed, {results['fail']} failed")
sys.exit(results["fail"] != 0)
