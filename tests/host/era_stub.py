#!/usr/bin/env python3
"""era_stub.py PORT STATS [options] - ISSUE-0021 D2: a legacy-only (2025-11-25) MCP server over
Streamable HTTP, small and configurable, for the client's era rules. It counts every message it
receives and every tools/call it carries out, and writes the counts to STATS (JSON) after each.

  --probe KIND      the answer to a request before initialize: 400plain (default), 400json, 404,
                    405, 200err (a JSON-RPC -32601 in a 200), 200wrongid, 500, modern32022 (400, -32022 naming
                    2026-07-28 only)
  --session         mint an MCP-Session-Id at initialize and require it afterwards (404 when unknown)
  --expire-after N  forget the session after N tools/* requests carried out
  --version V       the protocolVersion initialize answers (default 2025-11-25)
  --slow-probe MS   wait before answering a request before initialize
  --slow-init MS    wait before answering initialize
  --sse             answer requests as text/event-stream
  --host ADDR       the address to listen on (default 127.0.0.1)
"""
import argparse, json, threading, time, uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ap = argparse.ArgumentParser()
ap.add_argument("port", type=int)
ap.add_argument("stats")
ap.add_argument("--probe", default="400plain")
ap.add_argument("--session", action="store_true")
ap.add_argument("--expire-after", type=int, default=0)
ap.add_argument("--version", default="2025-11-25")
ap.add_argument("--slow-probe", type=int, default=0)
ap.add_argument("--slow-init", type=int, default=0)
ap.add_argument("--sse", action="store_true")
ap.add_argument("--resume", choices=("ok", "refuse"))
ap.add_argument("--retry-ms", type=int, default=25)
ap.add_argument("--host", default="127.0.0.1")   # the address to listen on (O10: the hosted bench's tap)
o = ap.parse_args()

lock = threading.Lock()
stats = {"received": {}, "executed_calls": 0, "sessions_minted": 0, "headers": []}
resumable = {}          # event id -> (session, version, authorization, response)
sessions = {}           # id -> tools/* requests carried out
TOOLS = [{"name": "echo", "description": "Echo", "inputSchema": {"type": "object", "properties": {"text": {"type": "string"}}}},
         {"name": "count", "description": "Counts the calls carried out", "inputSchema": {"type": "object"}}]


def save():
    with open(o.stats, "w") as f:
        json.dump(stats, f)


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def send(self, status, body=None, ctype="application/json", extra=None):
        data = b"" if body is None else (body if isinstance(body, bytes) else json.dumps(body).encode())
        if body is not None and ctype == "application/json" and o.sse and status == 200:
            data = b"event: message\ndata: " + data + b"\n\n"
            ctype = "text/event-stream"
        self.send_response(status)
        if body is not None:
            self.send_header("Content-Type", ctype)
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if not o.resume:
            return self.send(405, b"", "text/plain")
        cursor = self.headers.get("Last-Event-ID")
        identity = tuple(self.headers.get(k) for k in ("Mcp-Session-Id", "MCP-Protocol-Version", "Authorization"))
        with lock:
            stats["received"]["GET"] = stats["received"].get("GET", 0) + 1
            record = resumable.pop(cursor, None)
            save()
        if o.resume == "refuse":
            return self.send(401, b"Refused GET", "text/plain")
        if not record or record[:3] != identity or self.path != "/mcp" or self.headers.get("Accept") != "text/event-stream":
            return self.send(400, b"Unexpected resume headers", "text/plain")
        return self.send(200, b"data: " + json.dumps(record[3]).encode() + b"\n\n", "text/event-stream")

    def do_DELETE(self):
        self.send(405, b"", "text/plain")

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        try:
            msg = json.loads(self.rfile.read(n))
        except Exception:
            return self.send(400, {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "Parse error"}})
        m, mid = msg.get("method"), msg.get("id")
        sid = self.headers.get("Mcp-Session-Id")
        with lock:
            stats["received"][m] = stats["received"].get(m, 0) + 1
            stats["headers"].append({"method": m, "version": self.headers.get("MCP-Protocol-Version"), "session": sid,
                                     "mcp_method": self.headers.get("Mcp-Method"), "meta": "_meta" in (msg.get("params") or {})})
            save()
        if m == "initialize":
            if o.slow_init: time.sleep(o.slow_init / 1000)
            extra = {}
            if o.session:
                s = uuid.uuid4().hex
                with lock:
                    sessions[s] = 0
                    stats["sessions_minted"] += 1
                    save()
                extra["Mcp-Session-Id"] = s
            return self.send(200, {"jsonrpc": "2.0", "id": mid, "result": {"protocolVersion": o.version,
                             "capabilities": {"tools": {}}, "serverInfo": {"name": "era-stub", "version": "1"}}}, extra=extra)
        if mid is None:                     # a notification
            return self.send(202)
        known = sid in sessions if o.session else self.headers.get("MCP-Protocol-Version") in ("2025-11-25", "2025-06-18", "2025-03-26")
        if not known:
            if o.session and sid:           # a session we do not (or no longer) know
                return self.send(404, {"jsonrpc": "2.0", "id": None, "error": {"code": -32001, "message": "Session not found"}})
            if o.slow_probe: time.sleep(o.slow_probe / 1000)
            p = o.probe
            if p == "400plain": return self.send(400, b"Bad Request: no session", "text/plain")
            if p == "400json": return self.send(400, {"jsonrpc": "2.0", "id": None, "error": {"code": -32000, "message": "Bad Request: Server not initialized"}})
            if p == "404": return self.send(404, b"Not Found", "text/plain")
            if p == "405": return self.send(405, b"", "text/plain")
            if p == "200err": return self.send(200, {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "Method not found"}})
            if p == "200wrongid":
                return self.send(200, {"jsonrpc": "2.0", "id": mid + 1,
                                       "result": {"supportedVersions": ["2026-07-28"]}})
            if p == "500": return self.send(500, b"oops", "text/plain")
            if p == "modern32022": return self.send(400, {"jsonrpc": "2.0", "id": mid, "error": {"code": -32022,
                                   "message": "Unsupported protocol version", "data": {"supported": ["2026-07-28"], "requested": "x"}}})
        if m == "tools/list":
            r = {"tools": TOOLS}
        elif m == "tools/call":
            with lock:
                stats["executed_calls"] += 1
                save()
                count = stats["executed_calls"]
            p = msg.get("params") or {}
            text = (p.get("arguments") or {}).get("text", "") if p.get("name") == "echo" else str(count)
            r = {"content": [{"type": "text", "text": text}], "isError": False}
        elif m == "ping":
            r = {}
        else:
            return self.send(200, {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "Method not found"}})
        if o.session and m.startswith("tools/"):
            with lock:
                sessions[sid] += 1
                if o.expire_after and sessions[sid] >= o.expire_after:
                    del sessions[sid]
        answer = {"jsonrpc": "2.0", "id": mid, "result": r}
        if o.resume and m == "tools/call":
            cursor = uuid.uuid4().hex
            identity = tuple(self.headers.get(k) for k in ("Mcp-Session-Id", "MCP-Protocol-Version", "Authorization"))
            with lock:
                resumable[cursor] = (*identity, answer)
            return self.send(200, f"retry: {o.retry_ms}\nid: {cursor}\ndata:\n\nid: uncommitted\n".encode(),
                             "text/event-stream")
        return self.send(200, answer)


save()
ThreadingHTTPServer((o.host, o.port), H).serve_forever()
