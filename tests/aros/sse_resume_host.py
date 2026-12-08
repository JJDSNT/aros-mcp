#!/usr/bin/env python3
"""Check the native Stage D SSE fixture in the runner's TAP namespace."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time

out = Path(os.environ["AROS_OUT"])
stats = out / "sse-stats.json"
stub = Path(__file__).resolve().parents[1] / "host" / "era_stub.py"

with subprocess.Popen([sys.executable, str(stub), "19100", str(stats), "--host",
                       "192.168.166.1", "--session", "--resume", "ok", "--retry-ms", "80"]) as peer:
    try:
        deadline = time.monotonic() + 30
        while not (out / "sse-finished").exists():
            if peer.poll() is not None or time.monotonic() >= deadline:
                raise SystemExit("native SSE client did not finish")
            time.sleep(0.1)
        result = (out / "sse-result").read_text()
        observed = json.loads(stats.read_text())
        print(result, observed, flush=True)
        if "RESULT: " not in result or observed["executed_calls"] != 1 or (
                observed["received"].get("tools/call"), observed["received"].get("GET")) != (1, 1):
            raise SystemExit("expected one execution and the result from exactly one GET")
    finally:
        peer.terminate()
