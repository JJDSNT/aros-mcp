#!/usr/bin/env python3
"""OpenCode O5.1 on emulated m68k (tests/aros/ocm68k.script): mcpattach built for m68k with contrib's
libcurl and OpenSSL. Run by run_aros_host.sh with CHECK=m68k_check.py.

    m68k_check.py BASE PASSWORD ENGINE_DIR AROS_OUT

Expected on an image without entropy.resource: mcpattach refuses at start, saying that OpenSSL
cannot make random bytes (without that check libcurl's global init was seen never to return there),
nothing attached at the engine, the native endpoint unaffected. PASS/FAIL and OBS lines.
"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402

ac.LOG = os.path.join(ac.OUT, "m68k.log")


def read(name):
    try:
        with open(os.path.join(ac.OUT, name), encoding="latin-1") as f:
            return f.read()
    except OSError:
        return ""


def main():
    end = time.monotonic() + 600
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "attach-exit.txt")):
        time.sleep(2)
    ac.obs("version", read("version.txt").strip().replace("\n", " "))
    out = read("attach.out")
    ac.obs("mcpattach said", out.strip().replace("\n", " | ")[:300])
    ac.check("m68k: mcpattach refused at start, loudly, for want of random bytes (no weak fallback, no hang)",
             "no entropy source" in out and "rc 20" in out, out[-200:])
    ac.check("m68k: never attached (no bridge log, nothing at the engine)", not ac.evs(ev="state", text="attached"))
    st, b = ac.api("GET", "/api/mcp")
    ac.obs("engine's MCP list", json.dumps(b)[:200])
    end = time.monotonic() + 60
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "all-done")):
        time.sleep(1)
    nat = read("native.log")
    ac.check("m68k: the native endpoint (mcp.library) ran and stopped cleanly beside it", "stopped rc 0" in nat, nat[:200])
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
