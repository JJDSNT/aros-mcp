#!/usr/bin/env python3
"""tlscall_host.py - ISSUE-0013 T4, the host's side of tlscall.script: certificates for
hostbox.local and 192.168.166.1 made on the spot (CA in $AROS_OUT/ca.crt, where AROS reads it as
SYS:out/ca.crt), and the five OpenSSL servers tlscall.c expects from port 9441. Waits for AROS's
calls-done, then checks that none of the refused servers received a byte of the request, and
reports the AROS side's log."""
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "host"))
from tls_stub import Stub, make_set

out = os.environ["AROS_OUT"]; P = 9441; A = "192.168.166.1"
leaves = make_set(out, ["hostbox.local", A])
good = Stub(P, *leaves["good"], addr=A)
expired = Stub(P + 1, *leaves["expired"], addr=A)
untrusted = Stub(P + 2, *leaves["untrusted"], addr=A)
stall = Stub(P + 3, *leaves["good"], stall=True, addr=A)
plain = Stub(P + 4, *leaves["good"], plain=True, addr=A)
open(f"{out}/ready", "w").write("x")
t0 = time.time()
while not os.path.exists(f"{out}/calls-done") and time.time() - t0 < 600: time.sleep(0.2)
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f": {info}" if info else ""), flush=True); fails += not ok
log = open(f"{out}/tlscall.log", errors="replace").read() if os.path.exists(f"{out}/tlscall.log") else ""
print(log)
check("AROS reached the servers", good.handshakes > 0, f"{good.handshakes} handshakes")
check("nothing of a request reached the refused servers", expired.got == 0 and untrusted.got == 0,
      f"expired {expired.got}, untrusted {untrusted.got} bytes")
check("the stalled server was reached twice (timeout, cancel)", stall.accepted >= 2, f"{stall.accepted}")
check("AROS's checks", "0 failures" in log)
nolib = open(f"{out}/nolib.log", errors="replace").read() if os.path.exists(f"{out}/nolib.log") else ""
check("without mcptls.library a TLS call is refused, saying why", "no mcptls.library" in nolib, nolib.strip())
sys.exit(1 if fails else 0)
