#!/usr/bin/env python3
"""Exercise the same stdio peer pair in both eras and check framing failures."""
import json
import os
import subprocess
import sys

peer = sys.argv[1]

def pair(server_command, client_command):
    read_req, write_req = os.pipe()
    read_ans, write_ans = os.pipe()
    with subprocess.Popen(server_command, stdin=read_req, stdout=write_ans) as server, \
         subprocess.Popen(client_command, stdin=read_ans, stdout=write_req) as client:
        for fd in (read_req, write_req, read_ans, write_ans):
            os.close(fd)
        try:
            assert client.wait(10) == 0 and server.wait(10) == 0, client_command
        finally:
            for proc in (client, server):
                if proc.poll() is None:
                    proc.kill()


for era in ("modern", "legacy"):
    pair([peer], [peer, era])
    print(f"PASS direct stdio: {era}")

if len(sys.argv) == 3:
    sdk_fixture = sys.argv[2]
    pair(["node", sdk_fixture, "--server"], [peer, "legacy"])
    subprocess.run(["node", sdk_fixture, os.path.abspath(peer)], check=True, timeout=10)
    print("PASS legacy stdio in both directions with the TypeScript SDK")

ping = b'{"jsonrpc":"2.0","id":"peer","method":"ping"}'
run = subprocess.run([peer], input=ping + b"\r\n" + ping + b"\n", capture_output=True, timeout=10)
assert run.returncode == 0 and [json.loads(line)["id"] for line in run.stdout.splitlines()] == ["peer", "peer"]

for bad in (ping, b" " * 4097 + b"\n", ping + b"\rX\n"):
    run = subprocess.run([peer], input=bad, capture_output=True, timeout=10)
    assert run.returncode == 20 and not run.stdout, run

invalid_utf8 = ping.replace(b"peer", b"\xff") + b"\n"
run = subprocess.run([peer], input=invalid_utf8, capture_output=True, timeout=10)
assert run.returncode == 0 and json.loads(run.stdout)["error"]["code"] == -32700
print("PASS CRLF and LF, coalesced records, truncated EOF, oversized frame, invalid CR/UTF-8")
