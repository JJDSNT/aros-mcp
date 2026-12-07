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


def stage(name):
    t = read("stage." + name).strip()
    return t or None


def main():
    # 1. the minimal probes, read first: they say which layer failed if the integration did
    for prog, steps in (("crt", ("main", "mcplib", "end")), ("ssl", ("main", "mcplib", "rand", "end")),
                        ("curl", ("main", "rand", "curl-init", "curl-version", "end")),
                        ("curl0", ("main", "curl-init", "curl-version", "end"))):
        got = {st: stage(f"{prog}-{st}") for st in steps}
        ac.obs(f"probe st_{prog}", "; ".join(f"{k}: {v}" for k, v in got.items() if v) + (" | HUNG" if stage(prog + "-hung") else ""))
    ac.check("probe st_crt: loaded, reached main, opened mcp.library, ended", bool(stage("crt-end")) and "open" in (stage("crt-mcplib") or ""))
    ac.check("probe st_ssl: a ~3 MB binary loads and reaches main", bool(stage("ssl-main")))
    r = stage("ssl-rand") or ""
    ac.check("probe st_ssl: RAND_bytes refuses, loudly, without entropy.resource (rc 0 and a reason)",
             r.split(" ms ")[-1].startswith("rc 0") and len(r.split()) > 4, r)
    ac.obs("probe st_curl: curl_global_init after a failed RAND", stage("curl-init") or ("never returned" if stage("curl-begin") else "not reached"))
    ac.obs("probe st_curl0: curl_global_init alone", stage("curl0-curl-init") or ("never returned" if stage("curl0-curl-begin") else "not reached"))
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
