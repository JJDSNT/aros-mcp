#!/usr/bin/env python3
"""ardactl_check.py SCHEMA - ISSUE-0018 P2, P3 from the host: memory reading and control tools."""
import base64, json, os, socket, sys
import jsonschema
schema = json.load(open(sys.argv[1])); IP, PORT = "192.168.166.2", 8765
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
def call(name, args=None):
    st, d = post("tools/call", {"name": name, "arguments": args or {}}, name)
    try: jsonschema.Draft202012Validator({**schema, "$ref": "#/$defs/CallToolResultResponse"}).validate(d); v = ""
    except Exception as e: v = str(e)[:150]
    r = d.get("result", {})
    return st == 200 and not v, r, r.get("structuredContent", {}), d
def ok(r): return not r.get("isError")
def text(r): return json.dumps(r.get("content"))[:200]

st, d = post("tools/list")
ann = {t["name"]: t.get("annotations", {}) for t in d["result"]["tools"]}
check("read-only tools say so; changing ones say whether they may destroy",
      ann["arda_peek"].get("readOnlyHint") is True and ann["arda_getenv"].get("readOnlyHint") is True
      and ann["arda_setenv"] == {"readOnlyHint": False, "destructiveHint": True}
      and ann["arda_mkdir"] == {"readOnlyHint": False, "destructiveHint": False}
      and ann["arda_reboot"].get("destructiveHint") is True, ann)
check("RUN, JOBS and WAIT are not tools at all", not any(n in ann for n in ("arda_run", "arda_jobs", "arda_wait")))

# P2: memory
v, r, sc, d = call("arda_libs")
base = next(x["BASE"] for x in sc["records"] if x.get("NAME") == "exec.library")
v, r, sc, d = call("arda_peek", {"address": base, "length": 64})
check("peek of exec.library's base: 4 lines of 16 bytes", v and ok(r) and len(sc["records"]) == 4 and all("HEX" in x for x in sc["records"]), text(r) if not ok(r) else len(sc["records"]))
v, r, sc, d = call("arda_peek", {"address": base, "length": 16, "quad": True})
check("peek in 64-bit words", v and ok(r) and all("VALUE" in x for x in sc["records"]), sc)
v, r, sc, d = call("arda_peek", {"address": "0x10", "length": 16})
check("peek outside known memory: ARDA refuses (its code only)", v and r.get("isError") and "ERR 403" in text(r), text(r))
v, r, sc, d = call("arda_peek", {"address": "16; REBOOT"})
check("peek with a non-hex address refused here", r.get("isError") and "0x" in text(r), text(r))
v, r, sc, d = call("arda_tasks", {"filter": "AROSTCP"})
addr = sc["records"][0]["ADDR"]
v, r, sc, d = call("arda_stack", {"task": addr})
check("stack of AROSTCP by its address answered", v and ok(r) and "SP" in sc.get("fields", {}), text(r) if not ok(r) else sc["fields"])
v, r, sc, d = call("arda_stack", {"task": "AROSTCP"})
print("     note: STACK by the CLI's command name:", "answered" if ok(r) else text(r))
v, r, sc, d = call("arda_backtrace", {"task": "AROSTCP"})
check("backtrace of a waiting task: frames", v and ok(r) and any("FRAME" in x for x in sc["records"]) or "FRAMES" in sc.get("fields", {}),
      text(r) if not ok(r) else sc.get("fields"))

# P3: environment
v, r, sc, d = call("arda_setenv", {"name": "MCPTEST", "value": "hello world"})
check("setenv", v and ok(r) and sc.get("text") == "SET", sc)
v, r, sc, d = call("arda_getenv", {"name": "MCPTEST"})
check("getenv gives the value back", v and ok(r) and sc.get("text") == "hello world", sc)
v, r, sc, d = call("arda_setenv", {"name": "MCPTEST", "value": "a\nREBOOT"})
check("a value with a newline refused", r.get("isError") and "printable" in text(r), text(r))
v, r, sc, d = call("arda_setenv", {"name": "MCPTEST"})
v2, r2, sc2, d2 = call("arda_getenv", {"name": "MCPTEST"})
check("unset, then getenv: ERR 404 as an error result", sc.get("text") == "UNSET" and r2.get("isError") and "ERR 404" in text(r2), (sc, text(r2)))

# P3: files, under RAM: only
for p in ("SYS:S/Startup-Sequence", "RAM:/x", "RAM:a//b", "RAM:x:y", "ram:a b", "S:x"):
    v, r, sc, d = call("arda_get", {"path": p})
    check(f"path {p!r} refused before ARDA", r.get("isError") and "allowed" in text(r), text(r))
v, r, sc, d = call("arda_mkdir", {"path": "RAM:mcpdir"})
check("mkdir", v and ok(r) and sc.get("text") == "CREATED", sc)
body = "línea uno\nline two\n"
v, r, sc, d = call("arda_put", {"path": "RAM:mcpdir/t.txt", "content": body})
check("put", v and ok(r) and sc.get("text") == f"WROTE {len(body.encode())}", (sc, text(r)))
v, r, sc, d = call("arda_get", {"path": "RAM:mcpdir/t.txt"})
check("get gives the same text back", v and ok(r) and sc.get("text") == body and sc.get("size") == len(body.encode()), sc)
v, r, sc, d = call("arda_put", {"path": "RAM:mcpdir/b.bin", "content": "a\x01\x02b"})
v, r, sc, d = call("arda_get", {"path": "RAM:mcpdir/b.bin"})
check("a file that is not text comes as base64", v and ok(r) and base64.b64decode(sc.get("base64", "")) == b"a\x01\x02b", sc)
v, r, sc, d = call("arda_dir", {"path": "RAM:mcpdir"})
check("dir lists both", v and ok(r) and sorted(x.get("NAME") for x in sc["records"]) == ["b.bin", "t.txt"], sc)
v, r, sc, d = call("arda_get", {"path": "RAM:mcpdir/none"})
check("a missing file: ERR 404 as an error result", r.get("isError") and "ERR 404" in text(r), text(r))
for p in ("RAM:mcpdir/t.txt", "RAM:mcpdir/b.bin", "RAM:mcpdir"):
    v, r, sc, d = call("arda_delete", {"path": p})
    check(f"delete {p}", v and ok(r) and sc.get("text") == "DELETED", sc)

# P3: break, log clear, reboot
v, r, sc, d = call("arda_tasks", {"filter": "Wait"})
names = [x["NAME"] for x in sc.get("records", []) if " " not in x.get("NAME", " ")]
check("a task to break found", bool(names), sc.get("records"))
if names:
    v, r, sc, d = call("arda_break", {"task": names[0]})
    check("break sends Ctrl-C", v and ok(r) and sc.get("fields", {}).get("SIGNAL") == "CTRL_C", (sc, text(r)))
v, r, sc, d = call("arda_break", {"task": "no_such_task"})
check("break of no task: ERR 404", r.get("isError") and "ERR 404" in text(r), text(r))
v, r, sc, d = call("arda_log_clear")
check("log clear", v and ok(r) and sc.get("text", "").startswith("CLEARED"), sc)
for c in ("", "yes", "REBOOT THIS MACHINE"):
    v, r, sc, d = call("arda_reboot", {"confirm": c})
    check(f"reboot with confirm {c!r} refused", r.get("isError") and "not rebooted" in text(r), text(r))
v, r, sc, d = call("arda_tasks", {"filter": "ardamcp"})
check("still up after the refused reboots", v and ok(r))
print(f"{fails} failures"); sys.exit(fails != 0)
