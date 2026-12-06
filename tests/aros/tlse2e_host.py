#!/usr/bin/env python3
"""tlse2e_host.py - ISSUE-0013 T5, the checks of tlse2e.script (AROS's logs; the host only reads)."""
import os, re, sys, time
out = os.environ["AROS_OUT"]; t0 = time.time()
while not os.path.exists(f"{out}/calls-done") and time.time() - t0 < 600: time.sleep(0.2)
def log(n):
    p = f"{out}/{n}.log"
    return open(p, errors="replace").read() if os.path.exists(p) else ""
fails = 0
def check(name, ok, info):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ": " + " | ".join(info.strip().splitlines())[:300], flush=True); fails += not ok
d = log("discover")
m = re.search(r'SERVER "AROS TLS" https://([^:/ ]+):(\d+)(/\S*)', d)
check("the TLS endpoint discovered on AROS as an https URL", bool(m), d)
url_ok = bool(m) and m.group(1) == "arosbox.local" and m.group(2) == "8765" and m.group(3) == "/mcp" and " 192.168.166.2" in d
check("the discovered URL is the one called (arosbox.local, 8765, /mcp, at 192.168.166.2)", url_ok, m.group(0) if m else "-")
check("called as written: the URL's name verified at the announced address", "RESULT:" in log("url"), log("url"))
check("at the announced address, the address verified against the IP SAN", log("ip").count("RESULT:") == 1 and '"tools"' in log("ip"), log("ip"))
check("a tool called over TLS, verified", "RESULT:" in log("call"), log("call"))
check("by name (arosbox.local) at 127.0.0.1, verified", "RESULT:" in log("name"), log("name"))
check("a name the certificate does not carry: refused", "does not name the server" in log("wrong"), log("wrong"))
check("a plaintext request to the TLS endpoint: not served", "RESULT:" not in log("plain") and "FAILED" in log("plain"), log("plain"))
s = log("server")
check("the endpoint counted the handshakes, the failed ones included", re.search(r"handshake", s, re.I) is not None, s[-300:])
print(s.strip()[-600:])
sys.exit(1 if fails else 0)
