#!/usr/bin/env python3
"""tls_remote_check.py CAFILE [--name N] [--rounds R] - ISSUE-0013: an AROS endpoint with TLS,
from the host, by Python's ssl (OpenSSL). Fails on silence by itself: the first step needs an
answer, so it runs without the plaintext gate."""
import json, os, socket, ssl, statistics, sys, time
import jsonschema
ca = sys.argv[1]; IP, PORT = "192.168.166.2", 8765
name = sys.argv[sys.argv.index("--name") + 1] if "--name" in sys.argv else IP
rounds = int(sys.argv[sys.argv.index("--rounds") + 1]) if "--rounds" in sys.argv else 10
schema = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/spec/schema.json")))
fails = 0
def check(n, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + n + (": " + str(info)[:240] if info else ""), flush=True); fails += not ok
def ctx(maxv=None):
    c = ssl.create_default_context(cafile=ca)
    if maxv: c.maximum_version = maxv
    return c
def connect(c, timeout=60):
    t0 = time.monotonic()
    s = c.wrap_socket(socket.create_connection((IP, PORT), timeout), server_hostname=name)
    return s, time.monotonic() - t0
def post(c, method, params=None, tool=None):
    try: return post1(c, method, params, tool)
    except (OSError, ssl.SSLError, IndexError, ValueError) as e: return 0, {"error": repr(e)}, None, 0
def post1(c, method, params=None, tool=None):
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "tls_remote_check", "version": "1"}}, **(params or {})}}).encode()
    h = (f"POST /mcp HTTP/1.1\r\nHost: {IP}:{PORT}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
         f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: {method}\r\n" + (f"Mcp-Name: {tool}\r\n" if tool else "") +
         f"Content-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode()
    s, hs = connect(c)
    s.sendall(h + body); out = b""
    while True:
        try: b = s.recv(65536)
        except ssl.SSLEOFError: break
        if not b: break
        out += b
    v = s.version(); s.close()
    head, _, payload = out.partition(b"\r\n\r\n")
    return int(head.split()[1]), json.loads(payload) if payload else {}, v, hs
def valid(d, kind):
    try: jsonschema.Draft202012Validator({**schema, "$ref": "#/$defs/" + kind}).validate(d); return ""
    except Exception as e: return str(e)[:150]

st, d, v, hs = post(ctx(), "server/discover")
check(f"TLS 1.3 to {name}, certificate verified: server/discover valid", st == 200 and v == "TLSv1.3" and not valid(d, "DiscoverResultResponse"), (st, v, f"{hs:.2f} s"))
if st != 200: print("1 failures"); sys.exit(1)
st, d, v, hs = post(ctx(ssl.TLSVersion.TLSv1_2), "tools/list")
check("TLS 1.2: tools/list valid", st == 200 and v == "TLSv1.2" and not valid(d, "ListToolsResultResponse"), (st, v))
st, d, v, hs = post(ctx(), "tools/call", {"name": "list_volumes", "arguments": {}}, "list_volumes")
check("tools/call list_volumes through TLS, valid", st == 200 and not valid(d, "CallToolResultResponse") and d["result"].get("isError") is False, (st, json.dumps(d.get("result", {}).get("structuredContent"))[:120]))
s = socket.create_connection((IP, PORT), 10); s.sendall(b"POST /mcp HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n"); s.settimeout(15)
try: got = s.recv(100)
except OSError: got = b""
s.close()
check("plain HTTP on the TLS port: no HTTP in clear", not got.startswith(b"HTTP/"), got[:16])
s = socket.create_connection((IP, PORT), 10); s.sendall(bytes.fromhex("16030100c8010000c40303") + os.urandom(40)); s.close()
st, d, v, hs = post(ctx(), "server/discover")
check("after a broken handshake it still answers", st == 200, st)
times = {}
for ver, mx in (("1.3", None), ("1.2", ssl.TLSVersion.TLSv1_2)):
    t = []
    for i in range(rounds):
        try: s, hs = connect(ctx(mx)); s.close(); t.append(hs)
        except (OSError, ssl.SSLError) as e: print(f"     handshake TLS {ver} round {i}: {e!r}")
    times[ver] = t
    if t: print(f"     handshake TLS {ver} (ECDSA P-256), {len(t)} of {rounds} rounds: median {statistics.median(t):.3f} s, min {min(t):.3f}, max {max(t):.3f}")
check("every handshake completed", all(len(t) == rounds for t in times.values()))
st, d, v, hs = post(ctx(), "server/discover")
check("still answers at the end", st == 200, st)
print(f"{fails} failures"); sys.exit(fails != 0)
