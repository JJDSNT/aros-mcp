#!/usr/bin/env python3
"""Real-socket checks; responses validated against the official MCP schema.
usage: wire.py POSIX_SERVER_BINARY SCHEMA_JSON   (needs python3-jsonschema)"""
import sys, json, signal, socket, subprocess, time, threading, jsonschema

PORT = 18765
schema = json.load(open(sys.argv[2]))
srv = subprocess.Popen([sys.argv[1], str(PORT), "1500"], stderr=subprocess.PIPE)
fails = checks = 0

def check(name, ok, info=""):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print("FAIL", name, info)

def conn():
    for _ in range(50):
        try: return socket.create_connection(("127.0.0.1", PORT), 5)
        except ConnectionRefusedError: time.sleep(.1)
    raise SystemExit("server did not start")

def raw(data, step=0):
    s = conn()
    if step:
        for i in range(0, len(data), step):
            s.sendall(data[i:i + step]); time.sleep(.0005)
    else: s.sendall(data)
    out = b""
    while True:
        b = s.recv(65536)
        if not b: break
        out += b
    s.close()
    head, _, body = out.partition(b"\r\n\r\n")
    return int(head.split()[1]), head, body

def meta(v="2026-07-28"):
    return {"io.modelcontextprotocol/protocolVersion": v, "io.modelcontextprotocol/clientCapabilities": {},
            "io.modelcontextprotocol/clientInfo": {"name": "wire.py", "version": "1"}}

def msg(method, v="2026-07-28", **p):
    return json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": {"_meta": meta(v), **p}}).encode()

def post(body, *extra, step=0, host=f"127.0.0.1:{PORT}"):
    h = ["POST /mcp HTTP/1.1", f"Host: {host}", "Content-Type: application/json",
         "Accept: application/json, text/event-stream", f"Content-Length: {len(body)}", *extra]
    return raw("\r\n".join(h).encode() + b"\r\n\r\n" + body, step)

def hdr(method, name=None, v="2026-07-28"):
    return [f"MCP-Protocol-Version: {v}", f"Mcp-Method: {method}"] + ([f"Mcp-Name: {name}"] if name else [])

def valid(name, body, kind):
    try:
        jsonschema.Draft202012Validator({**schema, "$ref": "#/$defs/" + kind}).validate(json.loads(body))
        check(name, True)
    except Exception as e: check(name, False, str(e)[:300])

try:
    for step in (0, 1, 7):
        st, h, b = post(msg("server/discover"), *hdr("server/discover"), step=step)
        check("discover", st == 200 and b"application/json" in h)
        valid("discover schema", b, "DiscoverResultResponse")
    st, h, b = post(msg("tools/list"), *hdr("tools/list")); check("list", st == 200)
    valid("list schema", b, "ListToolsResultResponse")
    for t, a in (("list_volumes", {}), ("echo", {"n": 3}), ("echo", {"n": 99}), ("fail", {}), ("huge", {})):
        st, h, b = post(msg("tools/call", name=t, arguments=a), *hdr("tools/call", t)); check(t, st == 200)
        valid(t + " schema", b, "CallToolResultResponse")
    r = json.loads(post(msg("tools/call", name="list_volumes"), *hdr("tools/call", "list_volumes"))[2])["result"]
    check("text mirrors structured", json.loads(r["content"][0]["text"]) == r["structuredContent"])
    st, h, b = post(msg("tools/list", v="1900-01-01"), *hdr("tools/list", v="1900-01-01"))
    check("version", st == 400); valid("version schema", b, "UnsupportedProtocolVersionError")
    st, h, b = post(msg("tools/list"), *hdr("tools/call")); check("mismatch", st == 400)
    valid("mismatch schema", b, "HeaderMismatchError")
    st, h, b = post(msg("x/y"), *hdr("x/y")); check("unknown", st == 404 and json.loads(b)["error"]["code"] == -32601)
    st, h, b = post(b"{"); check("parse", st == 400); valid("parse schema", b, "JSONRPCErrorResponse")
    st, h, b = post(b'{"jsonrpc":"2.0","method":"notifications/x"}'); check("notification", st == 202 and b == b"")
    check("origin", post(msg("tools/list"), *hdr("tools/list"), "Origin: http://evil.example")[0] == 403)
    check("host", post(msg("tools/list"), *hdr("tools/list"), host="evil.example")[0] == 403)
    check("get", raw(f"GET /mcp HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\n\r\n".encode())[0] == 405)
    check("big head", raw(b"POST /mcp HTTP/1.1\r\nX: " + b"a" * 9000)[0] == 431)
    check("big body", post(b"", )[0] == 400 and raw(f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nContent-Type: application/json\r\nContent-Length: 16385\r\n\r\n".encode())[0] == 413)
    s = conn(); s.sendall(b"POST /mcp HT"); s.close()                 # disconnect in the head
    s = conn(); s.sendall(f"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nContent-Type: application/json\r\nContent-Length: 50\r\n\r\n{{".encode()); s.close()
    check("alive after disconnects", post(msg("tools/list"), *hdr("tools/list"))[0] == 200)
    # lifecycle
    def call(ms):
        b = msg("tools/call", name="sleep", arguments={"ms": ms})
        return post(b, *hdr("tools/call", "sleep"))
    t0 = time.time(); ts = [threading.Thread(target=call, args=(400,)) for _ in range(2)]
    [t.start() for t in ts]; [t.join() for t in ts]
    check("two workers run together", time.time() - t0 < .75, time.time() - t0)
    t0 = time.time(); st = call(5000)[0]
    check("run timeout", st == 504 and 1.3 < time.time() - t0 < 2.5, (st, time.time() - t0))
    for _ in range(3):
        b = msg("tools/call", name="sleep", arguments={"ms": 60000})
        s = conn(); s.sendall("\r\n".join(["POST /mcp HTTP/1.1", f"Host: 127.0.0.1:{PORT}", "Content-Type: application/json",
            f"Content-Length: {len(b)}", *hdr("tools/call", "sleep")]).encode() + b"\r\n\r\n" + b)
        time.sleep(.15); s.close()
    time.sleep(.2); t0 = time.time()
    check("workers free after disconnects", call(10)[0] == 200 and time.time() - t0 < .5)
    idle = [conn() for _ in range(8)]; time.sleep(.2)
    f = conn(); check("full", f.recv(100).startswith(b"HTTP/1.1 503")); f.close()
    st = idle[0].recv(100); check("read timeout", st.startswith(b"HTTP/1.1 408"), st)
    [s.close() for s in idle]; time.sleep(.2)
    check("alive after full", post(msg("tools/list"), *hdr("tools/list"))[0] == 200)
    for _ in range(200): post(msg("tools/list"), *hdr("tools/list"))
    check("alive after 200", srv.poll() is None)
    b = msg("tools/call", name="sleep", arguments={"ms": 60000})
    hang = conn(); hang.sendall("\r\n".join(["POST /mcp HTTP/1.1", f"Host: 127.0.0.1:{PORT}", "Content-Type: application/json",
            f"Content-Length: {len(b)}", *hdr("tools/call", "sleep")]).encode() + b"\r\n\r\n" + b)
    time.sleep(.2)
finally:
    srv.send_signal(signal.SIGTERM)
    err = srv.stderr.read().decode()
    check("clean stop with running work", srv.wait(5) == 0 and "loop rc=0" in err, err[-300:])
    check("cancel reached the tool", err.count("sleep cancelled") == 5, err.count("sleep cancelled"))
    check("no sanitizer report", "ERROR" not in err and "WARNING" not in err and "runtime error" not in err, err[:500])
print(checks, "checks,", fails, "failures")
sys.exit(fails != 0)
