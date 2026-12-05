#!/usr/bin/env python3
"""Holds the name "AROS Conflict" for another host: answers every probe or query
for it, so that AROS must take another name."""
import os, socket, struct, sys, time
IF, GRP = "192.168.166.1", ("224.0.0.251", 5353)
L = [b"AROS Conflict", b"_agents", b"_tcp", b"local"]
enc = lambda ls: b"".join(bytes([len(x)]) + x for x in ls) + b"\0"
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("", 5353))
s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GRP[0]) + socket.inet_aton(IF))
s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(IF)); s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
d = struct.pack("!HHH", 0, 0, 1) + enc([b"linuxpeer", b"local"])
m = struct.pack("!6H", 0, 0x8400, 0, 1, 0, 0) + enc(L) + struct.pack("!HHIH", 33, 0x8001, 120, len(d)) + d
end, answered = time.time() + 12, 0
s.settimeout(.2); s.sendto(m, GRP)
while time.time() < end:
    try: q, a = s.recvfrom(9000)
    except socket.timeout: continue
    if a[0] == "192.168.166.2" and not q[2] & 0x80 and b"AROS Conflict\x07_agents" in q: s.sendto(m, GRP); answered += 1
print("answered", answered)
sys.exit(0 if answered else 1)      # no probe from AROS seen: nothing was tested
