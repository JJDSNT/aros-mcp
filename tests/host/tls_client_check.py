#!/usr/bin/env python3
"""tls_client_check.py CLIENT SERVER KEYDIR - ISSUE-0013 T4: the TLS client (mcp_call_tls over
mcp_tls_client, tests/host/tls_client.c) against our own server (posix_server_tls) and against
OpenSSL servers (Python ssl) with certificates made here: a CA and a server certificate it signed,
one expired, one not valid yet, one for another name, one from an authority not trusted. Checks
verification of the authority, the name (DNS and IP) and the dates; that nothing of the request is
sent when verification fails; the absolute deadline during a stalled handshake; cancellation from
another thread during the handshake; TLS 1.2 against OpenSSL; a plaintext server refused; and the
client's arena back to its base after every call, failed ones included."""
import os, socket, ssl, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tls_stub import Stub, make_set

client, server, keys = sys.argv[1], sys.argv[2], sys.argv[3]
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (": " + str(info)[:300] if info else ""), flush=True)
    fails += not ok

tmp = tempfile.mkdtemp()
leaves = make_set(tmp, ["localhost", "127.0.0.1"])
good, expired, future, wrongname, untrusted = (leaves[k] for k in ("good", "expired", "future", "wrongname", "untrusted"))
CA = f"{tmp}/ca.crt"

def run(name, port, timeout=8000, cancel=0, rounds=1, ca=CA):
    p = subprocess.run([client, ca, name, str(port), str(timeout), str(cancel), str(rounds)], capture_output=True, text=True, timeout=120)
    lines = [l for l in p.stdout.splitlines() if l.startswith("rc=")]
    rows = [dict(kv.split("=", 1) for kv in l.split(" ") if "=" in kv) for l in lines]
    whys = [l.split("why=")[1].split(" flags=")[0] for l in lines]
    for r, w in zip(rows, whys): r["why"] = w
    return p.returncode, rows, p.stdout + p.stderr

# 1. Our own server (mbedTLS), the certificate signed by the CA made here.
env = dict(os.environ, TLS_CERT=good[0], TLS_KEY=good[1])
srv = subprocess.Popen([server, "18891", "3000"], env=env, stderr=subprocess.PIPE, text=True)
for i in range(100):
    try: socket.create_connection(("127.0.0.1", 18891), 0.2).close(); break
    except OSError: time.sleep(0.05)
rc, rows, out = run("localhost", 18891, rounds=5)
check("our server, DNS name verified: 5 calls answered, arena back to its base each time",
      rc == 0 and len(rows) == 5 and all(r["rc"] == "0" and r["answer"] == "1" for r in rows), out[-300:])
rc, rows, out = run("127.0.0.1", 18891)
check("our server, IP address verified against the IP subjectAltName", rc == 0 and rows and rows[0]["answer"] == "1", out[-200:])
rc, rows, out = run("arosbox.local", 18891)
check("a name the certificate does not carry is refused", rows and rows[0]["rc"] == "8" and "does not name" in rows[0]["why"] and rc == 0, out[-200:])
rc, rows, out = run("localhost", 18891, ca=f"{keys}/ec.crt")
check("an authority that did not sign the certificate is refused", rows and rows[0]["rc"] == "8" and "trusted" in rows[0]["why"] and rc == 0, out[-200:])
srv.terminate(); srv.wait()

# 2. OpenSSL servers.
def stub_case(title, leaf, expect_ok, why=None, maxver=None, name="localhost"):
    s = Stub(18892, *leaf, maxver=maxver)
    rc, rows, out = run(name, 18892)
    if expect_ok:
        check(title, rc == 0 and rows and rows[0]["answer"] == "1" and s.got > 0, out[-200:])
    else:
        check(title, rc == 0 and rows and rows[0]["rc"] == "8" and why in rows[0]["why"], out[-200:])
        check("  and nothing of the request reached the server", s.got == 0, f"{s.got} bytes")
    s.close(); time.sleep(0.3)
stub_case("OpenSSL server, TLS 1.3: answered", good, True)
stub_case("OpenSSL server limited to TLS 1.2: answered", good, True, maxver=ssl.TLSVersion.TLSv1_2)
stub_case("an expired certificate is refused", expired, False, "expired")
stub_case("a certificate not valid yet is refused", future, False, "not valid yet")
stub_case("a certificate for another name is refused", wrongname, False, "does not name")
stub_case("a certificate from an untrusted authority is refused", untrusted, False, "trusted")

# 3. Deadline and cancellation while the handshake stalls (the server accepts and never answers).
s = Stub(18893, *good, stall=True)
rc, rows, out = run("localhost", 18893, timeout=1500)
el = int(rows[0]["elapsed"]) if rows else -1
check("a stalled handshake ends at the call's deadline (1.5 s), as a timeout", rows and rows[0]["rc"] == "3" and 1400 <= el <= 2500 and rc == 0, out[-200:])
rc, rows, out = run("localhost", 18893, timeout=20000, cancel=400)
el = int(rows[0]["elapsed"]) if rows else -1
check("cancelled from another task during the handshake: ends at once, as cancelled", rows and rows[0]["rc"] == "4" and 300 <= el <= 1500 and rc == 0, out[-200:])
s.close(); time.sleep(0.3)

# 4. A plaintext HTTP server: the handshake fails, no plaintext request is sent.
s = Stub(18894, *good, plain=True)
rc, rows, out = run("localhost", 18894)
check("a plaintext server: refused as a TLS failure, before any certificate", rows and rows[0]["rc"] == "8" and "before the certificate" in rows[0]["why"] and rc == 0, out[-200:])
s.close()

# 5. Nothing listening: a connect failure, not a TLS one.
rc, rows, out = run("localhost", 18899)
check("nothing listening: a connect failure", rows and rows[0]["rc"] == "1" and rc == 0, out[-200:])
print(f"{fails} failures"); sys.exit(fails != 0)
