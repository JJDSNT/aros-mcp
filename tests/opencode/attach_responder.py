#!/usr/bin/env python3
"""OpenCode pilot, step 2: a minimal client-MCP responder for the engine's attachment route.

Opens the outbound WebSocket the engine expects (GET /api/experimental/client-mcp, upgrade), acts as
the MCP server and logs every frame both ways. One fixed catalog of deterministic, read-only test
tools. Test-only: the pilot's diagnostic responder, not the AROS delivery. Importable (Responder) by
pilot_check.py, or run alone:

    attach_responder.py --base http://127.0.0.1:4096 --name arostest --dir DIR --log FILE
        [--auth basic|token|ticket|none] [--password PW] [--slow-ms N] [--seconds S]
"""
import argparse
import asyncio
import base64
import json
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

import websockets

TOOLS = [
    {"name": "fixed_volumes", "description": "Read-only test tool: returns a fixed list of volume names (OpenCode pilot).",
     "inputSchema": {"type": "object", "properties": {"tag": {"type": "string"}}},
     "annotations": {"readOnlyHint": True}},
    {"name": "error_tool", "description": "Read-only test tool: always answers isError.",
     "inputSchema": {"type": "object"}, "annotations": {"readOnlyHint": True}},
]
LATE = {"name": "late_tool", "description": "Added after list_changed.", "inputSchema": {"type": "object"},
        "annotations": {"readOnlyHint": True}}


class Responder:
    """One attachment. Options: base, name, dir, auth (basic|token|ticket|none), password, slow_ms,
    close_on_call (close the socket on a tools/call instead of answering), origin, ticket (reuse a
    given ticket), label (put into fixed_volumes' answer, to tell two attachments apart)."""

    def __init__(self, **o):
        self.o = o
        self.frames = []          # (t, direction, message)
        self.t0 = time.monotonic()
        self.ws = None
        self.status = None        # HTTP status of a refused handshake
        self.closed = asyncio.Event()
        self.close_code = None
        self.tools = [dict(t) for t in TOOLS]
        self.used_ticket = None
        self.task = None

    def note(self, d, m):
        self.frames.append((round(time.monotonic() - self.t0, 3), d, m))
        if self.o.get("log"):
            with open(self.o["log"], "a") as f:
                f.write(json.dumps({"t": self.frames[-1][0], "dir": d, "msg": m}) + "\n")

    def cred(self, pw=None):
        return base64.b64encode(f"opencode:{self.o.get('password', '') if pw is None else pw}".encode()).decode()

    def query(self, extra=None):
        q = {"name": self.o["name"]}
        if self.o.get("dir"):
            q["location[directory]"] = self.o["dir"]
        q.update(extra or {})
        return urllib.parse.urlencode(q)

    def mint_ticket(self):
        req = urllib.request.Request(f"{self.o['base']}/api/experimental/client-mcp/token?{self.query()}", method="POST",
                                     headers={"x-opencode-ticket": "1", "authorization": "Basic " + self.cred()})
        with urllib.request.urlopen(req, timeout=10) as r:
            body = json.loads(r.read())
        return body, (body.get("data") or body).get("ticket")

    def methods_in(self, method):
        return [m for _, d, m in self.frames if d == "in" and isinstance(m, dict) and m.get("method") == method]

    async def open(self):
        o, headers, extra = self.o, {}, {}
        auth = o.get("auth", "basic")
        if auth == "basic":
            headers["authorization"] = "Basic " + self.cred()
        elif auth == "token":
            extra["auth_token"] = self.cred()
        elif auth == "ticket":
            t = o.get("ticket")
            if not t:
                body, t = self.mint_ticket()
                self.note("ticket", body)
            self.used_ticket = t
            extra["ticket"] = t
        if o.get("origin"):
            headers["origin"] = o["origin"]
        url = o["base"].replace("http", "ws", 1) + "/api/experimental/client-mcp?" + self.query(extra)
        try:
            self.ws = await websockets.connect(url, additional_headers=headers, max_size=4 << 20, ping_interval=None)
        except websockets.InvalidStatus as e:
            self.status = e.response.status_code
            self.note("refused", self.status)
            self.closed.set()
            return False
        self.note("open", None)
        self.task = asyncio.create_task(self.reader())
        return True

    async def send(self, msg):
        self.note("out", msg)
        await self.ws.send(json.dumps(msg))

    async def send_raw(self, text):
        self.note("out-raw", text)
        await self.ws.send(text)

    async def list_changed(self):
        self.tools.append(dict(LATE))
        await self.send({"jsonrpc": "2.0", "method": "notifications/tools/list_changed"})

    async def answer(self, m):
        method, mid, p = m.get("method"), m.get("id"), m.get("params") or {}
        try:
            if method == "initialize":
                await self.send({"jsonrpc": "2.0", "id": mid, "result": {
                    "protocolVersion": p.get("protocolVersion", "2025-11-25"),
                    "capabilities": {"tools": {"listChanged": True}},
                    "serverInfo": {"name": self.o["name"], "version": "0.1"}}})
            elif method == "ping":
                await self.send({"jsonrpc": "2.0", "id": mid, "result": {}})
            elif method == "tools/list":
                await self.send({"jsonrpc": "2.0", "id": mid, "result": {"tools": self.tools}})
            elif method == "tools/call":
                name = p.get("name")
                if self.o.get("close_on_call"):
                    self.note("close-on-call", mid)
                    await self.ws.close(1001, "going away")
                    return
                if name not in [t["name"] for t in self.tools]:
                    await self.send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": f"Unknown tool: {name}"}})
                    return
                if self.o.get("slow_ms"):
                    await asyncio.sleep(self.o["slow_ms"] / 1000)
                if name == "error_tool":
                    res = {"content": [{"type": "text", "text": "the tool failed on purpose"}], "isError": True}
                else:
                    text = "RAM Disk\nSystem\nWork" + (f"\n[{self.o['label']}]" if self.o.get("label") else "")
                    res = {"content": [{"type": "text", "text": text if name == "fixed_volumes" else "late"}]}
                await self.send({"jsonrpc": "2.0", "id": mid, "result": res})
            else:
                await self.send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"Method not found: {method}"}})
        except websockets.ConnectionClosed:
            pass

    async def reader(self):
        try:
            async for raw in self.ws:
                try:
                    m = json.loads(raw)
                except ValueError:
                    self.note("in-raw", str(raw)[:200])
                    continue
                self.note("in", m)
                if isinstance(m, dict) and "method" in m and "id" in m:
                    asyncio.create_task(self.answer(m))
        except websockets.ConnectionClosed:
            pass
        self.close_code = self.ws.close_code
        self.note("closed", {"code": self.ws.close_code, "reason": self.ws.close_reason})
        self.closed.set()

    async def wait_attached(self, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if any(d == "out" and isinstance(m, dict) and "tools" in (m.get("result") or {}) for _, d, m in self.frames):
                return True
            if self.closed.is_set():
                return False
            await asyncio.sleep(0.05)
        return False

    async def close(self):
        if self.ws and not self.closed.is_set():
            await self.ws.close(1000)
            await asyncio.wait_for(self.closed.wait(), 5)


async def cli(a):
    r = Responder(base=a.base, name=a.name, dir=a.dir, log=a.log, auth=a.auth, password=a.password, slow_ms=a.slow_ms)
    if not await r.open():
        return 2
    try:
        await asyncio.wait_for(r.closed.wait(), a.seconds or None)
    except asyncio.TimeoutError:
        await r.close()
    return 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--name", required=True)
    ap.add_argument("--dir")
    ap.add_argument("--log")
    ap.add_argument("--auth", default="basic", choices=["basic", "token", "ticket", "none"])
    ap.add_argument("--password", default="")
    ap.add_argument("--slow-ms", type=int, default=0)
    ap.add_argument("--seconds", type=float, default=0)
    sys.exit(asyncio.run(cli(ap.parse_args())))
