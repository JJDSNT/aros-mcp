#!/usr/bin/env python3
"""Calls the AROS server every 0.25 s for 40 s and says, per 2 s, what came back."""
import http.client, json, time, collections, sys
t0, rows = time.monotonic(), collections.OrderedDict()
P = {"_meta": {"io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientInfo": {"name": "b", "version": "0"}, "io.modelcontextprotocol/clientCapabilities": {}}, "name": "list_volumes", "arguments": {}}
while time.monotonic() - t0 < 40:
    try:
        c = http.client.HTTPConnection("192.168.166.2", 8765, timeout=2)
        c.request("POST", "/mcp", json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": P}), {"Content-Type": "application/json", "Accept": "application/json, text/event-stream", "MCP-Protocol-Version": "2026-07-28", "Mcp-Method": "tools/call", "Mcp-Name": "list_volumes"})
        r = c.getresponse(); b = r.read(); k = f"{r.status}" + ("" if b'"isError":false' in b else " " + b[-80:].decode("latin1"))
        c.close()
    except Exception as e: k = type(e).__name__
    s = int(time.monotonic() - t0) // 2 * 2
    rows.setdefault(s, collections.Counter())[k] += 1
    time.sleep(.25)
for s, c in rows.items(): print(s, dict(c))
ok = sum(c.get("200", 0) for c in rows.values())
print("answered 200:", ok)
sys.exit(0 if ok else 1)          # silence is not a result
