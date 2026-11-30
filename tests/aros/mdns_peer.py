#!/usr/bin/env python3
"""Independent mDNS peer on the host side of the tap (no AROS code): checks what
AROS publishes, calls it, announces peers of its own, and waits for goodbyes."""
import os, socket, struct, subprocess, sys, time

IF, GRP = "192.168.166.1", ("224.0.0.251", 5353)
OUT, MCPCALL = os.environ["AROS_OUT"], sys.argv[1]
TYPE, SUB = "_agents._tcp.local", "_mcp._sub._agents._tcp.local"
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("", 5353))
s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GRP[0]) + socket.inet_aton(IF))
s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(IF))
s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
fails = n = 0

def check(what, ok, info=""):
    global fails, n
    n += 1
    fails += not ok
    print("PASS" if ok else "FAIL", what, info if not ok else "", flush=True)

def enc(name):
    return b"".join(bytes([len(l)]) + l for l in ([x.encode() for x in name.split(".")] if isinstance(name, str) else name)) + b"\0"

def inst(label): return [label.encode()] + [x.encode() for x in TYPE.split(".")]

def name(m, o):
    out, end, hops = [], None, 0
    while True:
        l = m[o]
        if l & 0xC0:
            if end is None: end = o + 2
            o = (l & 63) << 8 | m[o + 1]; hops += 1
            if hops > 50: raise ValueError
            continue
        o += 1
        if not l: return out, end or o
        out.append(m[o:o + l]); o += l

def records(m):
    _, fl, qd, an, ns, ar = struct.unpack("!6H", m[:12])
    if not fl & 0x8000: return []
    o, r = 12, []
    for _ in range(qd): _, o = name(m, o); o += 4
    for _ in range(an + ns + ar):
        nm, o = name(m, o)
        t, c, ttl, ln = struct.unpack("!HHIH", m[o:o + 10]); o += 10
        d = m[o:o + ln]
        if t == 12: d = name(m, o)[0]
        if t == 33: d = (struct.unpack("!H", m[o + 4:o + 6])[0], name(m, o + 6)[0])
        r.append((b".".join(nm).decode(), t, ttl, d)); o += ln
    return r

def collect(sec, until=lambda r: False):
    got, end = [], time.time() + sec
    while time.time() < end and not until(got):
        s.settimeout(max(.01, end - time.time()))
        try: m, a = s.recvfrom(9000)
        except socket.timeout: break
        if a[0] == "192.168.166.2": got += records(m)
    return got

def ask(*qs):
    s.sendto(struct.pack("!6H", 0, 0, len(qs), 0, 0, 0) + b"".join(enc(q) + struct.pack("!HH", t, 1) for q, t in qs), GRP)

def rr(nm, t, d, ttl=120, flush=False): return enc(nm) + struct.pack("!HHIH", t, 0x8001 if flush else 1, ttl, len(d)) + d

def announce(label, txt, ttl=120, port=9000):
    host = "linuxpeer.local"
    r = [rr(TYPE, 12, enc(inst(label)), ttl), rr(SUB, 12, enc(inst(label)), ttl),
         rr(inst(label), 33, struct.pack("!HHH", 0, 0, port) + enc(host), ttl, True),
         rr(inst(label), 16, b"".join(bytes([len(x)]) + x for x in txt), ttl, True),
         rr(host, 1, socket.inet_aton(IF), ttl, True)]
    if ttl == 0: r = r[:4]
    s.sendto(struct.pack("!6H", 0, 0x8400, 0, len(r), 0, 0) + b"".join(r), GRP)

ME = "AROS Test." + TYPE
ask((SUB, 12)); r = collect(3, lambda g: any(x[1] == 16 for x in g))
time.sleep(1.1); ask((SUB, 12), (ME, 33), (ME, 16)) ; r += collect(3, lambda g: any(x[1] == 16 for x in g) and any(x[1] == 33 for x in g))
check("subtype PTR", any(x[0] == SUB and x[1] == 12 and b".".join(x[3]).decode() == ME for x in r), r)
ask((TYPE, 12)); r2 = collect(3, lambda g: any(x[0] == TYPE for x in g))
check("type PTR", any(x[0] == TYPE and x[1] == 12 and b".".join(x[3]).decode() == ME for x in r + r2), r2)
srv = [x[3] for x in r if x[0] == ME and x[1] == 33]
check("SRV port", bool(srv) and srv[0][0] == 8765, srv)
txt = [x[3] for x in r if x[0] == ME and x[1] == 16]
check("exactly the draft's TXT, txtvers first", bool(txt) and txt[0] == b"\x09txtvers=1\x09proto=mcp\x09path=/mcp\x14proto-ver=2026-07-28", txt)
h = b".".join(srv[0][1]).decode() if srv else "?"
ask((h, 1)); a = [x[3] for x in r + collect(3, lambda g: any(x[1] == 1 for x in g)) if x[0] == h and x[1] == 1]
check("A record of the SRV target", socket.inet_aton("192.168.166.2") in a, (h, a))
p = subprocess.run([MCPCALL, socket.inet_ntoa(a[0]) if a else "0.0.0.0", str(srv[0][0] if srv else 1), "/mcp", "tools/call", "list_volumes"], capture_output=True, text=True)
check("call through what was discovered", p.returncode == 0 and '"System"' in p.stdout, p.stdout + p.stderr)

ok = [b"txtvers=1", b"proto=mcp", b"path=/a", b"proto-ver=2026-07-28", b"unknown=x"]
for _ in range(2):
    announce("Linux Peer", ok); announce("Bad Path", [b"txtvers=1", b"proto=mcp", b"path=/x y\x1b[2J"], port=9001)
    announce("Wrong Proto", [b"txtvers=1", b"proto=a2a", b"path=/a"], port=9002); announce('Evil"\\Name\x1b', ok, port=9003)
    time.sleep(1)
time.sleep(4)
announce("Linux Peer", [b"txtvers=1", b"PROTO=mcp", b"path=/changed"]); time.sleep(4)
announce("Linux Peer", ok, ttl=0); print("announced and withdrawn", flush=True)
g = collect(40, lambda g: any(x[0] in (TYPE, SUB) and x[1] == 12 and x[2] == 0 for x in g))
check("goodbye when the server stops", any(x[0] in (TYPE, SUB) and x[1] == 12 and x[2] == 0 and b".".join(x[3]).decode() == ME for x in g), g)
print(n, "checks,", fails, "failures")
sys.exit(fails != 0)
