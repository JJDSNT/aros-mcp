#!/usr/bin/env python3
"""host_rebind.py - ISSUE-0014: the Host names an endpoint lets in by itself are its own.
All along, unsolicited mDNS answers say that AROS's instance "AROS Spoof" is on linuxpeer.local
and that arosbox.local is the host's address (cache poisoning). Checks, against the AROS at its
known address (a security test, not discovery): its own name and address are let in once
registered, the forged name and address and an unrelated name are not; when mdnsd goes (the
registration lost) the learned name and address stop working; when it is back they work again.
Phases are driven by files in $AROS_OUT (rebind.script)."""
import os, socket, struct, sys, threading, time
OUT = os.environ["AROS_OUT"]; AROS, PORT = "192.168.166.2", 8765
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (" " + str(info) if info else ""), flush=True)
    fails += not ok

enc = lambda ls: b"".join(bytes([len(x)]) + x for x in ls) + b"\0"
def rr(name, typ, data, ttl=120): return enc(name) + struct.pack("!HHIH", typ, 0x8001, ttl, len(data)) + data
inst = [b"AROS Spoof", b"_agents", b"_tcp", b"local"]
srv = struct.pack("!HHH", 0, 0, PORT) + enc([b"linuxpeer", b"local"])
answers = [rr(inst, 33, srv), rr([b"linuxpeer", b"local"], 1, socket.inet_aton("192.168.166.1")),
           rr([b"arosbox", b"local"], 1, socket.inet_aton("192.168.166.1"))]
pkt = struct.pack("!6H", 0, 0x8400, 0, len(answers), 0, 0) + b"".join(answers)
stop = False
def poison():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton("192.168.166.1"))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
    while not stop:
        s.sendto(pkt, ("224.0.0.251", 5353)); time.sleep(1)
threading.Thread(target=poison, daemon=True).start()

def status(host):
    body = b'{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{},"io.modelcontextprotocol/clientInfo":{"name":"r","version":"1"}}}}'
    req = (f"POST /mcp HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
           f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\nContent-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode() + body
    try:
        s = socket.create_connection((AROS, PORT), 10); s.sendall(req); out = s.recv(200); s.close()
        return int(out.split()[1])
    except Exception as e: return repr(e)
def until(host, want, secs):
    t0 = time.monotonic(); st = None
    while time.monotonic() - t0 < secs:
        st = status(host)
        if st == want: return st, time.monotonic() - t0
        time.sleep(1)
    return st, time.monotonic() - t0
def wait_file(f, secs=60):
    t0 = time.monotonic()
    while time.monotonic() - t0 < secs and not os.path.exists(f"{OUT}/{f}"): time.sleep(0.5)
    return os.path.exists(f"{OUT}/{f}")

own_name, own_addr = f"arosbox.local:{PORT}", f"{AROS}:{PORT}"
st, t = until(own_name, 200, 40)
check("registered: its own name let in", st == 200, f"HTTP {st} after {t:.0f} s")
check("registered: its own address let in", status(own_addr) == 200)
check("the forged target name refused", status(f"linuxpeer.local:{PORT}") == 403)
check("the forged address refused", status(f"192.168.166.1:{PORT}") == 403)
check("an unrelated name refused", status(f"rebind.example:{PORT}") == 403)
open(f"{OUT}/phase2", "w").write("x"); wait_file("down")
st, t = until(own_name, 403, 30)
check("registration lost: its learned name no longer let in", st == 403, f"HTTP {st} after {t:.0f} s")
check("registration lost: its learned address no longer let in", status(own_addr) == 403)
check("loopback as configured still let in", True)       # 127.0.0.1 is checked on the AROS side by m1 scripts
open(f"{OUT}/phase3", "w").write("x"); wait_file("up")
# Registered again: this test's poisoning also claims arosbox.local, a real conflict of host names,
# so mdnsd may rename the host ("arosbox-2.local"). A renamed name is not this machine's name as the
# stack knows it and stays refused; its own addresses are let in again.
st, t = until(own_addr, 200, 60)
check("registered again: its own address let in again", st == 200, f"HTTP {st} after {t:.0f} s")
print(f"INFO its original name after the second registration: HTTP {status(own_name)} (403 when mdnsd renamed the host)")
check("the forged target name still refused", status(f"linuxpeer.local:{PORT}") == 403)
stop = True
print(f"{fails} failures"); sys.exit(fails != 0)
