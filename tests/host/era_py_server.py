#!/usr/bin/env python3
"""era_py_server.py PORT [--stateless] [--json] [--idle S] - ISSUE-0021 D2: the Python SDK `mcp`
2.3.0 server (dual-era: a legacy client through an initialize session, a modern one statelessly)
over Streamable HTTP on 127.0.0.1:PORT/mcp, for our client. Test-only (build/era-venv)."""
import argparse
from mcp.server.mcpserver import MCPServer

ap = argparse.ArgumentParser()
ap.add_argument("port", type=int)
ap.add_argument("--stateless", action="store_true")
ap.add_argument("--json", action="store_true")
ap.add_argument("--idle", type=float, default=1800)
o = ap.parse_args()

server = MCPServer("py-era", version="2.3.0")
calls = {"n": 0}


@server.tool()
def echo(text: str) -> str:
    """Echo the text back."""
    return text


@server.tool()
def count() -> str:
    """How many times count was carried out."""
    calls["n"] += 1
    return str(calls["n"])


server.run(transport="streamable-http", host="127.0.0.1", port=o.port, stateless_http=o.stateless,
           json_response=o.json, session_idle_timeout=o.idle)
