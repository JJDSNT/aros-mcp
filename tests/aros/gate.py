#!/usr/bin/env python3
"""gate.py IP:PORT [--within S] -- COMMAND...
Runs COMMAND only once the AROS side answers: a TCP connection to IP:PORT and one valid MCP
transaction (server/discover, a JSON-RPC result naming protocol 2026-07-28). Tried for up to S
seconds (default 60). Without it nothing is measured: prints BENCH INVALID and exits 3, so that
a run where the host never reached AROS cannot pass. The server must accept "IP:PORT" as Host
(mcpserver: HOST IP). See docs/test-benches.md."""
import json, os, socket, sys, time

argv = sys.argv[1:]
if "--" not in argv or not argv or ":" not in argv[0]:
    sys.exit(__doc__)
k = argv.index("--"); opts, cmd = argv[:k], argv[k + 1:]
within = float(opts[opts.index("--within") + 1]) if "--within" in opts else 60.0
ip, port = opts[0].rsplit(":", 1); port = int(port)
body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "server/discover", "params": {"_meta": {
    "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
    "io.modelcontextprotocol/clientInfo": {"name": "gate.py", "version": "1"}}}}).encode()
req = ("POST /mcp HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: application/json\r\n"
       "Accept: application/json, text/event-stream\r\nMCP-Protocol-Version: 2026-07-28\r\n"
       "Mcp-Method: server/discover\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % (ip, port, len(body))).encode() + body

def once():
    s = socket.create_connection((ip, port), 5)
    s.settimeout(10)
    s.sendall(req)
    out = b""
    while True:
        b = s.recv(65536)
        if not b: break
        out += b
    s.close()
    head, _, payload = out.partition(b"\r\n\r\n")
    if not head.startswith(b"HTTP/1.1 200"): return "status " + head[:40].decode("latin1")
    r = json.loads(payload).get("result", {})
    return None if "2026-07-28" in r.get("supportedVersions", []) else "no supported version in the result"

t0, why, tries = time.monotonic(), "never tried", 0
while time.monotonic() - t0 < within:
    tries += 1
    try:
        why = once()
        if why is None: break
    except Exception as e: why = f"{type(e).__name__}: {e}"
    time.sleep(1)
if why is not None:
    print(f"BENCH INVALID: no valid MCP transaction with {ip}:{port} in {within:.0f} s, {tries} tries; last: {why}", flush=True)
    sys.exit(3)
print(f"gate: {ip}:{port} answered server/discover after {time.monotonic() - t0:.1f} s", flush=True)
sys.stdout.flush()
os.execvp(cmd[0], cmd)
