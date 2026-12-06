#!/usr/bin/env python3
"""tls_multi_check.py PROGRAM KEYDIR - ISSUE-0013 T2: three TLS endpoints and a plain one in one
program (tls_multi). Concurrent handshakes on all of them, from many client threads; the plain
endpoint served meanwhile; the third endpoint's arena too small for one handshake while the others
go on; endpoint 0 stopped and made again under load; every arena back to its value at the end."""
import json, os, signal, socket, ssl, subprocess, sys, threading, time

prog, keys = sys.argv[1], sys.argv[2]
MIN = int(os.environ.get("TLS_MULTI_MIN", "30"))     # answers expected per TLS endpoint (instrumented builds: fewer)
fails = 0
def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (": " + str(info)[:300] if info else ""), flush=True)
    fails += not ok

ctx = ssl.create_default_context(cafile=f"{keys}/ec.crt")
def body(port):
    b = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "server/discover", "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "m", "version": "1"}}}}).encode()
    return (f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
            f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: server/discover\r\nContent-Length: {len(b)}\r\nConnection: close\r\n\r\n").encode() + b
def ask(port, tls):
    s = socket.create_connection(("127.0.0.1", port), 10)
    if tls: s = ctx.wrap_socket(s, server_hostname="localhost")
    s.sendall(body(port)); out = b""
    try:
        while True:
            x = s.recv(65536)
            if not x: break
            out += x
    except (ssl.SSLError, OSError): pass
    s.close()
    return out.startswith(b"HTTP/1.1 200")

p = subprocess.Popen([prog, keys], stderr=subprocess.PIPE, text=True)
line = p.stderr.readline()
check("four endpoints up, three TLS instances", "instances 3" in line, line.strip())

results = {18894: [0, 0], 18895: [0, 0], 18896: [0, 0], 18897: [0, 0]}
lock = threading.Lock()
plain_lat = []
stop_at = time.monotonic() + 12
def worker(port, tls):
    while time.monotonic() < stop_at:
        t0 = time.monotonic()
        try: ok = ask(port, tls)
        except (ssl.SSLError, OSError): ok = False
        with lock:
            results[port][0 if ok else 1] += 1
            if not tls and ok: plain_lat.append(time.monotonic() - t0)
threads = [threading.Thread(target=worker, args=(port, port != 18897)) for port in (18894, 18895, 18896, 18897) for k in range(3)]
for t in threads: t.start()
time.sleep(4); p.send_signal(signal.SIGUSR1)       # endpoint 0 goes and comes back under load
time.sleep(4); p.send_signal(signal.SIGUSR1)
for t in threads: t.join()
print("     answered / failed per port:", results)
check("TLS endpoint 1 served throughout, concurrently with the others", results[18895][0] >= MIN and results[18895][1] == 0, results[18895])
check("TLS endpoint 0 served, apart from the moments it was being made again", results[18894][0] >= MIN // 2, results[18894])
check("the endpoint whose arena is too small refuses every handshake", results[18896][0] == 0 and results[18896][1] > 0, results[18896])
check("the plain endpoint served throughout, never failing", results[18897][0] > 50 and results[18897][1] == 0, results[18897])
if plain_lat:
    plain_lat.sort()
    print(f"     plain endpoint latency under TLS load: median {plain_lat[len(plain_lat)//2]*1000:.1f} ms, p95 {plain_lat[int(len(plain_lat)*.95)]*1000:.1f} ms")
p.send_signal(signal.SIGUSR2)
err = p.stderr.read(); p.wait(timeout=30)
print("     " + "\n     ".join(l for l in err.splitlines() if l.strip()))
check("endpoint 0 made again twice while the others served", err.count("restarted") == 2 and "restarted 2: instances 3" in err)
check("every arena back to its value after init; no instance left", p.returncode == 0 and "NOT BACK" not in err and "instances left 0; ok" in err, p.returncode)
print(f"{fails} failures"); sys.exit(fails != 0)
