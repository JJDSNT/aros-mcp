#!/usr/bin/env python3
"""Drives mcpcall for the client scenarios of the official conformance tool.
usage: conformance_client.py MCPCALL URL"""
import sys, os, json, subprocess, urllib.parse
u = urllib.parse.urlparse(sys.argv[2])
def call(*a):
    p = subprocess.run([sys.argv[1], "127.0.0.1", str(u.port), u.path or "/", *a], capture_output=True, text=True, timeout=20)
    print(a[:2], p.returncode, p.stdout[:300], p.stderr[:500], file=sys.stderr)
    return json.loads(p.stdout.split(": ", 1)[1]) if p.returncode == 0 else None
call("server/discover")
r = call("tools/list") or {"tools": []}
ctx = json.loads(os.environ.get("MCP_CONFORMANCE_CONTEXT", "{}")).get("toolCalls")
if ctx is None:
    ex = {"number": 2, "integer": 2, "string": "x", "boolean": True, "object": {}, "array": []}
    ctx = [{"name": t["name"], "arguments": {k: ex.get(v.get("type"), "x") for k, v in t["inputSchema"].get("properties", {}).items()}} for t in r["tools"]]
focal = next((t["inputSchema"] for t in r["tools"] if "$defs" in t["inputSchema"]), None)
if focal:   # json-schema-2020-12-preservation: send back the schema as we saw it
    for c in ctx:
        for k in c["arguments"]:
            if "schema" in k.lower(): c["arguments"][k] = focal
for c in ctx: call("tools/call", c["name"], json.dumps(c["arguments"], ensure_ascii=False))
