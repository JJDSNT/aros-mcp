#!/usr/bin/env python3
"""host_iface.py - ISSUE-0014: an address added to AROS's interface is let in as Host within seconds,
and refused within seconds once taken away (no 60 s wait). Phases by files in $AROS_OUT (iface.script)."""
import os, socket, sys, time
OUT = os.environ["AROS_OUT"]; AROS, PORT, EXTRA = "192.168.166.2", 8765, "192.168.166.9"
def status(host):
    body = b'{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{},"io.modelcontextprotocol/clientInfo":{"name":"i","version":"1"}}}}'
    req = (f"POST /mcp HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
           f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\nContent-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode() + body
    try:
        s = socket.create_connection((AROS, PORT), 10); s.sendall(req); out = s.recv(200); s.close(); return int(out.split()[1])
    except Exception as e: return repr(e)
def until(host, want, secs):
    t0 = time.monotonic(); st = None
    while time.monotonic() - t0 < secs:
        st = status(host)
        if st == want: return st, time.monotonic() - t0
        time.sleep(0.5)
    return st, time.monotonic() - t0
def wait_file(f, secs=60):
    t0 = time.monotonic()
    while time.monotonic() - t0 < secs and not os.path.exists(f"{OUT}/{f}"): time.sleep(0.3)
fails = 0
def check(n, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + n + (" " + info if info else ""), flush=True); fails += not ok
st, t = until(f"{AROS}:{PORT}", 200, 40)
check("published: its address let in", st == 200, f"after {t:.1f} s")
check("an address it does not have refused", status(f"{EXTRA}:{PORT}") == 403)
open(f"{OUT}/add", "w").write("x"); wait_file("added"); t0 = time.monotonic()
st, t = until(f"{EXTRA}:{PORT}", 200, 30)
check("an address added to the interface let in", st == 200, f"after {t:.1f} s")
open(f"{OUT}/del", "w").write("x"); wait_file("deleted")
st, t = until(f"{EXTRA}:{PORT}", 403, 30)
check("the address taken away refused again", st == 403, f"after {t:.1f} s")
check("its first address still let in", status(f"{AROS}:{PORT}") == 200)
print(f"{fails} failures"); sys.exit(fails != 0)
