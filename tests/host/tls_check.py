#!/usr/bin/env python3
"""tls_check.py SERVER KEYDIR - ISSUE-0013 on the host: the endpoint's TLS (mbedTLS from the AROS
tree's sources) against an independent implementation (Python's ssl, OpenSSL).

Starts SERVER (posix_server_tls) twice: with the default pool, then with a pool too small for one
handshake. Every check prints PASS or FAIL; exit 0 only when all pass."""
import json, os, signal, socket, ssl, subprocess, sys, time

server, keys = sys.argv[1], sys.argv[2]
PORT = 18890
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (": " + str(info)[:240] if info else ""), flush=True)
    fails += not ok

def start(env_extra):
    env = dict(os.environ, TLS_CERT=f"{keys}/ec.crt", TLS_KEY=f"{keys}/ec.key", **env_extra)
    p = subprocess.Popen([server, str(PORT), "3000"], env=env, stderr=subprocess.PIPE, text=True)
    for _ in range(100):
        try: socket.create_connection(("127.0.0.1", PORT), 0.2).close(); return p
        except OSError: time.sleep(0.05)
    raise SystemExit("server did not listen")

def stop(p):
    p.send_signal(signal.SIGINT)
    err = p.communicate(timeout=20)[1]
    return p.returncode, err

def ctx(minv=None, maxv=None, verify=True):
    c = ssl.create_default_context(cafile=f"{keys}/ec.crt") if verify else ssl._create_unverified_context()
    if minv: c.minimum_version = minv
    if maxv: c.maximum_version = maxv
    return c

def post(c, method, params=None, host="127.0.0.1", name=None):
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "tls_check", "version": "1"}}, **(params or {})}}).encode()
    h = (f"POST /mcp HTTP/1.1\r\nHost: {host}:{PORT}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
         f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: {method}\r\n" + (f"Mcp-Name: {name}\r\n" if name else "") +
         f"Content-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode()
    raw = socket.create_connection(("127.0.0.1", PORT), 10)
    s = c.wrap_socket(raw, server_hostname="localhost")
    s.sendall(h + body)
    out = b""
    while True:
        try: b = s.recv(65536)
        except ssl.SSLEOFError: break
        if not b: break
        out += b
    version = s.version()
    s.close()
    head, _, payload = out.partition(b"\r\n\r\n")
    return int(head.split()[1]), json.loads(payload) if payload else {}, version

# ---- the default pool ----
p = start({})
st, d, v = post(ctx(), "server/discover")
check("TLS 1.3, certificate verified for localhost: server/discover answered", st == 200 and v == "TLSv1.3" and "result" in d, (st, v))
st, d, v = post(ctx(maxv=ssl.TLSVersion.TLSv1_2), "tools/list")
check("TLS 1.2: tools/list answered", st == 200 and v == "TLSv1.2" and d.get("result", {}).get("tools"), (st, v))
st, d, v = post(ctx(), "tools/call", {"name": "sleep", "arguments": {"ms": 200}}, name="sleep")
check("a tool call through TLS", st == 200 and d.get("result", {}).get("isError") is False, (st, d.get("error")))
try:
    c = ctx(verify=False); c.set_ciphers("ALL:@SECLEVEL=0")
    c.minimum_version = c.maximum_version = ssl.TLSVersion.TLSv1_1
    post(c, "server/discover"); check("TLS 1.1 refused", False, "answered")
except ssl.SSLError as e:
    check("TLS 1.1 refused", True, e.reason)
except OSError as e:
    check("TLS 1.1 refused", True, e)
# plain HTTP on the TLS port: never an answer in clear
s = socket.create_connection(("127.0.0.1", PORT), 5)
s.sendall(b"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 0\r\n\r\n")
s.settimeout(5)
try: got = s.recv(4096)
except OSError: got = b""
s.close()
check("plain HTTP on the TLS port: no HTTP in clear", not got.startswith(b"HTTP/"), got[:20])
# silence after connecting: the handshake has the read time (3 s here), then the connection goes
s = socket.create_connection(("127.0.0.1", PORT), 5)
s.settimeout(10); t0 = time.monotonic()
try: got = s.recv(10)
except OSError: got = b""
dt = time.monotonic() - t0
s.close()
check("a silent client is let go after the read time", got == b"" and 2.5 < dt < 5, f"{dt:.1f} s")
# a client that trickles its handshake, one byte every 0.4 s: the deadline is absolute from the
# accept, not renewed by progress
hello = bytes.fromhex("16030100c8010000c40303") + os.urandom(32) + b"\x00" * 160
s = socket.create_connection(("127.0.0.1", PORT), 5); t0 = time.monotonic(); gone = None
try:
    for b in hello:
        s.sendall(bytes([b])); time.sleep(0.4)
        s.settimeout(0.01)
        try:
            if s.recv(10) == b"": gone = time.monotonic() - t0; break
        except socket.timeout: pass
        except OSError: gone = time.monotonic() - t0; break
except OSError: gone = time.monotonic() - t0
s.close()
check("a trickled handshake is dropped at the absolute deadline (3 s), progress or not", gone is not None and 2.5 < gone < 4.5,
      f"{gone:.1f} s" if gone else "never")
# at most conns / 2 = 4 handshakes at once: 4 silent connections hold them, a fifth is closed
silent = [socket.create_connection(("127.0.0.1", PORT), 5) for i in range(4)]
time.sleep(0.3)
try:
    x = ctx().wrap_socket(socket.create_connection(("127.0.0.1", PORT), 5), server_hostname="localhost"); x.close(); fifth = "done"
except (ssl.SSLError, OSError) as e:
    fifth = f"closed ({type(e).__name__})"
check("a fifth handshake beyond the limit of 4 is closed", fifth.startswith("closed"), fifth)
for x in silent: x.close()
time.sleep(0.3)
st, d, v = post(ctx(), "server/discover")
check("once they went, handshakes are taken again", st == 200, st)
# a handshake broken off half way, then a good one
s = socket.create_connection(("127.0.0.1", PORT), 5)
s.sendall(bytes.fromhex("16030100c8010000c40303") + os.urandom(40)); s.close()
st, d, v = post(ctx(), "server/discover")
check("after a broken handshake the endpoint still answers", st == 200, st)
# a client that does not trust the certificate (wrong name): the client refuses, as it must
try:
    raw = socket.create_connection(("127.0.0.1", PORT), 5)
    ctx().wrap_socket(raw, server_hostname="other.example").close(); check("a wrong name is refused by the client", False)
except ssl.SSLCertVerificationError:
    check("a wrong name is refused by the client", True)
# many in a row: the pool comes back (8 connections a time, 80 handshakes)
ok = 0
for i in range(80):
    try: ok += post(ctx(), "server/discover")[0] == 200
    except Exception: pass
check("80 handshakes in a row: the pool is given back", ok == 80, ok)
# 8 at once, each holding its connection open after the handshake
held = []
for i in range(8):
    raw = socket.create_connection(("127.0.0.1", PORT), 5)
    held.append(ctx().wrap_socket(raw, server_hostname="localhost"))
check("8 TLS connections at once (the profile's conns)", len(held) == 8)
try:
    raw = socket.create_connection(("127.0.0.1", PORT), 5); raw.settimeout(5)
    x = ctx().wrap_socket(raw, server_hostname="localhost"); x.close(); ninth = "handshake done"
except (ssl.SSLError, OSError) as e:
    ninth = f"refused ({type(e).__name__})"
check("a ninth is refused, not served in clear", ninth.startswith("refused"), ninth)
for h in held: h.close()
time.sleep(0.5)
st, d, v = post(ctx(), "server/discover")
check("after they close, served again", st == 200, st)
# HTTP/1.1 without ALPN, against clients that offer it (curl offers h2 and http/1.1)
body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "server/discover", "params": {"_meta": {
    "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
    "io.modelcontextprotocol/clientInfo": {"name": "curl", "version": "1"}}}})
cr = subprocess.run(["curl", "-sS", "-v", "--cacert", f"{keys}/ec.crt", "-X", "POST", f"https://localhost:{PORT}/mcp",
                     "-H", f"Host: 127.0.0.1:{PORT}", "-H", "Content-Type: application/json", "-H", "Accept: application/json, text/event-stream",
                     "-H", "MCP-Protocol-Version: 2026-07-28", "-H", "Mcp-Method: server/discover", "--data-binary", body],
                    capture_output=True, text=True, timeout=30)
alpn = [l.strip() for l in cr.stderr.splitlines() if "ALPN" in l]
check("curl (offers ALPN h2, http/1.1): HTTP/1.1 answer, certificate verified", cr.returncode == 0 and '"supportedVersions"' in cr.stdout
      and "HTTP/1.1 200" in cr.stderr, alpn[-1:] or cr.stderr[-200:])
req = (f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
       f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\nContent-Length: {len(body)}\r\nConnection: close\r\n\r\n{body}")
so = subprocess.run(["openssl", "s_client", "-connect", f"127.0.0.1:{PORT}", "-servername", "localhost", "-CAfile", f"{keys}/ec.crt",
                     "-verify_return_error", "-alpn", "http/1.1", "-quiet"], input=req, capture_output=True, text=True, timeout=30)
check("openssl s_client asking ALPN http/1.1: answered without it", "HTTP/1.1 200" in so.stdout, (so.stdout[:40], so.stderr[-120:]))
rc, err = stop(p)
check("stopped cleanly; handshakes counted", rc == 0 and "tls handshakes=" in err, err.strip().splitlines()[-1:])
check("the version and suite agreed are recorded, and the refusals at the limit counted",
      "last=TLSv1.3/TLS1-3-" in err and "refused=1 " in err, [l for l in err.splitlines() if l.startswith("tls h")])
base = int(err.split("tls base=")[1].split()[0]); in_use = int(err.split("in_use=")[1].split()[0])
check("every byte of the pool back after 90 handshakes, failed ones included", in_use == base, f"base {base}, at the end {in_use}")
print("     " + " | ".join(l for l in err.splitlines() if l.startswith(("tls", "loop"))))

# ---- a pool exhausted while connections are open: they go on, and memory comes back ----
p = start({"TLS_HEAP": "11000"})
held, failed = [], 0
for i in range(8):
    try:
        raw = socket.create_connection(("127.0.0.1", PORT), 5); raw.settimeout(10)
        held.append(ctx().wrap_socket(raw, server_hostname="localhost"))
    except (ssl.SSLError, OSError):
        failed += 1
check("a small pool: some handshakes done, the next ones fail", len(held) >= 1 and failed >= 1, f"{len(held)} held, {failed} failed")
answered = 0
for h in held:
    b = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "server/discover", "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "x", "version": "1"}}}}).encode()
    h.sendall((f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
               f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\nContent-Length: {len(b)}\r\nConnection: close\r\n\r\n").encode() + b)
    out = b""
    try:
        while True:
            x = h.recv(65536)
            if not x: break
            out += x
    except (ssl.SSLError, OSError): pass
    answered += out.startswith(b"HTTP/1.1 200")
    h.close()
check("the connections open before the pool ran out are all served", answered == len(held), f"{answered} of {len(held)}")
time.sleep(0.3)
st, d, v = post(ctx(), "server/discover")
check("once they closed, a new handshake fits again", st == 200, st)
rc, err = stop(p)
base = int(err.split("tls base=")[1].split()[0]); in_use = int(err.split("in_use=")[1].split()[0])
check("and the pool is back to its base", rc == 0 and in_use == base, f"base {base}, at the end {in_use}")

# ---- a pool too small for one handshake ----
p = start({"TLS_HEAP": "1"})
try:
    post(ctx(), "server/discover"); small = "answered"
except (ssl.SSLError, OSError) as e:
    small = f"refused ({type(e).__name__})"
check("pool too small: the handshake fails, nothing is taken from the system", small.startswith("refused"), small)
rc, err = stop(p)
check("and the endpoint stops cleanly", rc == 0, err.strip().splitlines()[-1:])

# ---- the pool's high mark (MBEDTLS_MEMORY_DEBUG in the host build) ----
def peak(n):
    p = start({})
    held = []
    for i in range(n):
        held.append(ctx().wrap_socket(socket.create_connection(("127.0.0.1", PORT), 5), server_hostname="localhost"))
    for h in held: h.close()
    rc, err = stop(p)
    return int(err.split("peak=")[1].split()[0])
p0, p1, p8 = peak(0), peak(1), peak(8)
print(f"     pool high mark: idle {p0} (the start() probe included), 1 connection {p1}, 8 at once {p8}: about {(p8 - p0) // 8} a connection")
check("8 connections within the pool the profile gives (base + 8 x 64 KB)", p8 <= 49152 + 8 * 65536, p8)
print(f"{fails} failures")
sys.exit(fails != 0)
