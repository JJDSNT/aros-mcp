#!/usr/bin/env python3
"""era_tls_check.py ERA_CLIENT_TLS POSIX_SERVER_TLS - ISSUE-0021 D2: TLS is orthogonal to the
era. Our client (one call kept across runs, a new TLS client a run, verification required)
against our TLS server, dual-era and modern-only, in each mode; the client's arena back to its
base after every run and no TLS instance left."""
import os, re, socket, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tls_stub import make_set

client, server = sys.argv[1], sys.argv[2]
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f"  [{str(info)[:400]}]" if info and not ok else ""), flush=True)
    fails += not ok

tmp = tempfile.mkdtemp()
good = make_set(tmp, ["localhost", "127.0.0.1"])["good"]
CA = f"{tmp}/ca.crt"

def start(port, nolegacy):
    env = dict(os.environ, TLS_CERT=good[0], TLS_KEY=good[1])
    if nolegacy: env["NOLEGACY"] = "1"
    p = subprocess.Popen([server, str(port), "60000"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    for _ in range(200):
        try: socket.create_connection(("127.0.0.1", port), 0.2).close(); return p
        except OSError: time.sleep(0.05)
    raise SystemExit("server did not start")

def run(port, mode, *steps):
    p = subprocess.run([client, str(port), mode, "15000", "0", *steps], capture_output=True, text=True, timeout=120,
                       env=dict(os.environ, ERA_TLSCA=CA, ERA_TLSNAME="localhost"))
    rows = [dict(kv.split("=", 1) for kv in l.split(" answer=")[0].split(" ")) | {"answer": l.split(" answer=", 1)[1]}
            for l in p.stdout.splitlines() if l.startswith("step=")]
    clean = p.returncode == 0 and "not back" not in p.stdout and "tls instances left 0" in p.stdout and "ERROR: " not in p.stderr
    return rows, clean, p.stdout[-400:] + p.stderr[-400:]

port = 19300
for nolegacy in (False, True):
    srv = start(port, nolegacy)
    conf = "modern-only" if nolegacy else "dual"
    for mode in ("auto", "modern", "legacy"):
        rows, clean, out = run(port, mode, "call:echo:{\"n\":4}", "list", "call:list_volumes:{}")
        if nolegacy and mode == "legacy":
            check(f"TLS, {conf}, legacy: refused at initialize, the call not sent", rows and rows[0]["rc"] == "12" and rows[0]["sent"] == "0" and clean, rows or out)
            continue
        era = "2" if mode == "legacy" else "1"
        good_rows = len(rows) == 3 and all(r["rc"] == "0" and r["kind"] == "0" and r["era"] == era for r in rows)
        probes = "1" if mode == "auto" else "0"
        inits = "1" if mode == "legacy" else "0"
        check(f"TLS, {conf}, {mode}: three runs over TLS, era {'legacy' if era == '2' else 'modern'}, probes {probes}, initialize {inits}",
              good_rows and rows[-1]["probes"] == probes and rows[-1]["inits"] == inits and '"n":4' in rows[0]["answer"], rows or out)
        check(f"  arena back to its base after every run, no instance left", clean, out)
    srv.terminate(); srv.wait()
    port += 1
print(f"{fails} failures")
sys.exit(fails != 0)
