#!/usr/bin/env python3
"""ardamcp_check.py SCHEMA - ISSUE-0018 P1 from the host: ARDA's tools through mcp.library."""
import json, os, socket, sys, time
import jsonschema
schema = json.load(open(sys.argv[1])); OUT = os.environ["AROS_OUT"]; IP, PORT = "192.168.166.2", 8765
fails = 0
def check(n, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + n + (": " + str(info)[:300] if info else ""), flush=True); fails += not ok
def post(method, params=None, name=None):
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "check", "version": "1"}}, **(params or {})}}).encode()
    h = (f"POST /mcp HTTP/1.1\r\nHost: {IP}:{PORT}\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n"
         f"MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: {method}\r\n" + (f"Mcp-Name: {name}\r\n" if name else "") +
         f"Content-Length: {len(body)}\r\nConnection: close\r\n\r\n").encode()
    s = socket.create_connection((IP, PORT), 20); s.sendall(h + body); out = b""
    while True:
        b = s.recv(65536)
        if not b: break
        out += b
    s.close()
    head, _, payload = out.partition(b"\r\n\r\n")
    return int(head.split()[1]), json.loads(payload) if payload else {}
def valid(doc, kind):
    try: jsonschema.Draft202012Validator({**schema, "$ref": "#/$defs/" + kind}).validate(doc); return ""
    except Exception as e: return str(e)[:200]
def call(name, args=None):
    st, d = post("tools/call", {"name": name, "arguments": args or {}}, name)
    return st, d, d.get("result", {})

st, d = post("tools/list")
names = sorted(t["name"] for t in d.get("result", {}).get("tools", []))
check("only the exposed tools are listed", names == sorted(["arda_version", "arda_sysinfo", "arda_tasks", "arda_log_read",
      "arda_net_interfaces", "arda_libs", "arda_symbol"]), names)
check("every description says what the tool may reveal",
      all("Reveals:" in t["description"] for t in d["result"]["tools"]))
for name, args, want in [("arda_version", {}, "text"), ("arda_sysinfo", {}, "fields"), ("arda_tasks", {}, "TASK"),
                         ("arda_tasks", {"filter": "AROSTCP"}, "TASK"), ("arda_net_interfaces", {}, "IFACE"),
                         ("arda_libs", {}, "LIB"), ("arda_log_read", {"count": 5}, "fields")]:
    st, d, r = call(name, args)
    v = valid(d, "CallToolResultResponse")
    sc = r.get("structuredContent", {})
    shape = ("text" in sc) if want == "text" else (sc.get("fields") if want == "fields" else any(x.get("tag") == want for x in sc.get("records", [])))
    check(f"{name} {args}: answered, valid, shaped", st == 200 and not v and not r.get("isError") and bool(shape),
          f"HTTP {st} {v} {json.dumps(sc)[:160]} {json.dumps(r.get('content'))[:200]} {json.dumps(d.get('error'))}")
st, d, r = call("arda_tasks", {"filter": "AROSTCP"})
check("a filter narrows the records", all("AROSTCP" in x.get("NAME", "").upper() for x in r["structuredContent"]["records"]) and r["structuredContent"]["records"],
      len(r["structuredContent"]["records"]))
st, d, r = call("arda_memory")
check("a tool not exposed is unknown", "error" in d and d["error"]["code"] == -32602, d.get("error"))
st, d, r = call("arda_tasks", {"filter": "a;b"})
check("a filter outside the allowed characters refused", r.get("isError") is True, r)
st, d, r = call("arda_tasks", {"filter": "x\nREBOOT"})
check("a newline in an argument never reaches ARDA", r.get("isError") is True or "error" in d, d)
st, d, r = call("arda_log_read", {"count": 1000})
check("a count beyond the schema's maximum refused", "error" in d or r.get("isError") is True, d.get("error") or r)
st, d, r = call("arda_symbol", {"addresses": ["0x0"]})
check("arda_symbol with a well-formed address answered", st == 200 and not r.get("isError"), r)
open(f"{OUT}/stop-arda", "w").write("x")
t0 = time.time()
while time.time() - t0 < 30 and not os.path.exists(f"{OUT}/arda-stopped"): time.sleep(0.5)
st, d, r = call("arda_version")
check("ARDA stopped: said, as an error result, the endpoint goes on", st == 200 and r.get("isError") is True, r)
st, d = post("tools/list")
check("the endpoint still answers", st == 200)
print(f"{fails} failures"); sys.exit(fails != 0)
