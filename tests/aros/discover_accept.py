#!/usr/bin/env python3
"""discover_accept.py SCHEMA_JSON [--within S] - acceptance of ISSUE-0014, the host's side.

Knows nothing of the AROS it looks for: no address, no host name, no port. Uses the host's own
DNS-SD (Avahi) to browse _agents._tcp, takes the first instance whose TXT says proto=mcp, builds
the URL from what was announced only (SRV target and port, TXT path), resolves the target's name by
mDNS, and completes an MCP transaction there (server/discover, tools/list, tools/call of the first
tool), each answer validated against the official schema. Prints every step; exit 0 only when all
of them worked. Fails on silence by itself (no gate: the gate needs the address).
--tls CAFILE (ISSUE-0013): the URL is https, as the draft builds it, and the certificate is verified
for the announced target name: the discovered URL must work as written."""
import json, socket, ssl, subprocess, sys, time
import jsonschema

schema = json.load(open(sys.argv[1]))
within = float(sys.argv[sys.argv.index("--within") + 1]) if "--within" in sys.argv else 90.0
tls = sys.argv[sys.argv.index("--tls") + 1] if "--tls" in sys.argv else None
def step(name, ok, info=""):
    print(("PASS " if ok else "FAIL ") + name + (": " + info if info else ""), flush=True)
    if not ok:
        sys.exit(1)

def browse():
    # -r resolve, -p parsable, -t terminate when the cache is listed; -k no lookup of type names
    out = subprocess.run(["avahi-browse", "-rptk", "_agents._tcp"], capture_output=True, text=True, timeout=30).stdout
    for line in out.splitlines():
        f = line.split(";")
        if len(f) >= 10 and f[0] == "=" and f[2] == "IPv4":
            txt = dict(t.strip('"').split("=", 1) for t in f[9].split('" "') if "=" in t.strip('"'))
            if txt.get("proto") == "mcp" and txt.get("path", "").startswith("/"):
                return {"iface": f[1], "name": f[3], "host": f[6], "address": f[7], "port": int(f[8]), "txt": txt}
    return None

t0, found = time.monotonic(), None
while time.monotonic() - t0 < within and not found:
    found = browse()
    if not found: time.sleep(3)
step("an MCP endpoint announced on the link", found is not None, f"after {time.monotonic() - t0:.0f} s" if found else "none")
url = f"{'https' if tls else 'http'}://{found['host']}:{found['port']}{found['txt']['path']}"
print(f"     instance \"{found['name']}\" on {found['iface']}, TXT {found['txt']}")
print(f"     URL from the announcement only: {url}" + ("" if tls else "  (the draft builds https; this bench is plaintext, ISSUE-0013)"))

res = subprocess.run(["avahi-resolve", "-4", "-n", found["host"]], capture_output=True, text=True, timeout=30).stdout.split()
addr = res[1] if len(res) >= 2 else None
step("the target's name resolved by mDNS", addr is not None, f"{found['host']} -> {addr}")

def post(method, params=None, name=None, host=None):
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": {"_meta": {
        "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {},
        "io.modelcontextprotocol/clientInfo": {"name": "discover_accept", "version": "1"}}, **(params or {})}}).encode()
    head = (f"POST {found['txt']['path']} HTTP/1.1\r\nHost: {host or found['host'] + ':' + str(found['port'])}\r\nContent-Type: application/json\r\n"
            f"Accept: application/json, text/event-stream\r\nMCP-Protocol-Version: 2026-07-28\r\nMcp-Method: {method}\r\n"
            + (f"Mcp-Name: {name}\r\n" if name else "") + f"Content-Length: {len(body)}\r\nConnection: close\r\n\r\n")
    s = socket.create_connection((addr, found["port"]), 30)
    if tls:   # verified for the name in the URL, as a client of that URL does
        s = ssl.create_default_context(cafile=tls).wrap_socket(s, server_hostname=found["host"])
    s.sendall(head.encode() + body)
    out = b""
    while True:
        try: b = s.recv(65536)
        except ssl.SSLEOFError: break
        if not b: break
        out += b
    s.close()
    h, _, payload = out.partition(b"\r\n\r\n")
    return int(h.split()[1]), payload

def valid(payload, kind):
    try:
        jsonschema.Draft202012Validator({**schema, "$ref": "#/$defs/" + kind}).validate(json.loads(payload))
        return ""
    except Exception as e:
        return str(e)[:200]

st, b = post("server/discover")
v = valid(b, "DiscoverResultResponse")
step("server/discover answered and valid", st == 200 and not v, f"HTTP {st} {v}")
print("     server:", json.loads(b)["result"]["_meta"].get("io.modelcontextprotocol/serverInfo"))
st, b = post("tools/list")
v = valid(b, "ListToolsResultResponse")
tools = json.loads(b).get("result", {}).get("tools", [])
step("tools/list answered and valid", st == 200 and not v and tools, f"HTTP {st}, {len(tools)} tools {v}")
name = tools[0]["name"]
st, b = post("tools/call", {"name": name, "arguments": {}}, name)
v = valid(b, "CallToolResultResponse")
r = json.loads(b).get("result", {})
step(f"tools/call {name} answered and valid", st == 200 and not v and not r.get("isError"), f"HTTP {st} {v}")
print("     result:", json.dumps(r.get("structuredContent", r.get("content")))[:300])
# The endpoint accepts by itself what it is announced under (no HOST given on the AROS side), and
# still refuses a name it is not announced under (DNS rebinding).
st, b = post("server/discover", host=f"{addr}:{found['port']}")
step("Host = the announced address accepted", st == 200, f"HTTP {st}")
st, b = post("server/discover", host=f"rebind.example:{found['port']}")
step("Host = a foreign name refused", st == 403, f"HTTP {st}")
print("ACCEPTED: found, resolved and used without knowing anything of the AROS beforehand" + (", over TLS verified for the announced name" if tls else ""))
