#!/usr/bin/env python3
"""era_client_check.py ERA_CLIENT POSIX_SERVER - ISSUE-0021 D2: our client (mcp_run_call, one call
kept across runs) against servers of both eras over Streamable HTTP, with a table of expected
outcomes. Servers: ours (posix_server) dual-era and modern-only; era_stub.py, a legacy-only server
with knobs that counts what reaches it; the Python SDK 2.3.0 server (dual-era, stateful and
stateless); the TypeScript reference server-everything (legacy). The rule checked everywhere:
nothing the caller asked for is sent twice, the era is found once per call, and a stale era ends
the run with STALE, effect none. Run with build/era-venv's Python; node_modules in build/era-node."""
import atexit, json, os, re, socket, subprocess, sys, time

LIVE = []  # every server started, stopped at exit even when a check raises

client, posix = sys.argv[1], sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))
py = sys.executable
node_dir = os.environ.get("ERA_NODE", os.path.join(here, "..", "..", "build", "era-node"))
scratch = os.environ.get("ERA_SCRATCH", os.path.join(here, "..", "..", "build", "era-scratch"))
os.makedirs(scratch, exist_ok=True)
OK, TIMEOUT, BREAK, CLOSED, STALE, ERA = 0, 3, 4, 5, 11, 12
RESULT, ERROR, INVALID = 0, 1, 2
MODERN, LEGACY = 1, 2
fails = 0
port = [19100]


def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f"  [{str(info)[:400]}]" if info and not ok else ""), flush=True)
    fails += not ok


def wait_port(p, proc, secs=15):
    for _ in range(int(secs * 20)):
        if proc.poll() is not None: raise SystemExit(f"server on {p} exited")
        try: socket.create_connection(("127.0.0.1", p), 0.2).close(); return
        except OSError: time.sleep(0.05)
    raise SystemExit(f"server on {p} did not start")


@atexit.register
def _reap():
    for p in LIVE:
        if p.poll() is None:
            p.kill()
            p.wait()


class Server:
    def __init__(self, argv, env=None, cwd=None, port_env=False):
        self.port = port[0]; port[0] += 1
        e = dict(os.environ, **(env or {}))
        if port_env: e["PORT"] = str(self.port)
        a = [x.replace("{port}", str(self.port)) for x in argv]
        self.proc = subprocess.Popen(a, env=e, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        LIVE.append(self.proc)
        wait_port(self.port, self.proc)

    def stop(self):
        self.proc.terminate()
        try: _, err = self.proc.communicate(timeout=10)
        except subprocess.TimeoutExpired: self.proc.kill(); _, err = self.proc.communicate()
        return err or ""


def posix_server(nolegacy=False):
    return Server([posix, "{port}", "60000"], {"NOLEGACY": "1"} if nolegacy else {})


def stub(*opts):
    path = os.path.join(scratch, f"stub-{port[0]}.json")
    s = Server([py, os.path.join(here, "era_stub.py"), "{port}", path, *opts])
    s.stats = path
    return s


def stats(s):
    with open(s.stats) as f: return json.load(f)


def run(srv, mode, *steps, timeout=8000, cancel=0):
    p = subprocess.run([client, str(srv.port), mode, str(timeout), str(cancel), *steps], capture_output=True, text=True, timeout=120)
    out = []
    for line in p.stdout.splitlines():
        m = re.match(r"step=(\d+) rc=(-?\d+) kind=(\d+) status=(\d+) era=(\d+) probes=(\d+) inits=(\d+) sent=(\d) elapsed=(\d+) "
                     r"why=(\d+) fallbacks=(\d+) pstatus=(\d+) pcode=(-?\d+) resets=(\d+) rwhy=(\d+) rstatus=(\d+) rcode=(-?\d+) answer=(.*)", line)
        if m:
            out.append(dict(zip(("step", "rc", "kind", "status", "era", "probes", "inits", "sent", "elapsed", "why", "fallbacks",
                                 "pstatus", "pcode", "resets", "rwhy", "rstatus", "rcode"), map(int, m.groups()[:17])),
                            answer=m.group(18)))
    if p.returncode or "ERROR: " in p.stderr or "runtime error" in p.stderr or "WARNING: ThreadSanitizer" in p.stderr:
        check(f"client exits clean ({mode} {' '.join(steps)[:60]})", False, p.stderr[-600:])
    return out


# observability (mcp_call.h MCP_WHY_*, MCP_RESET_*)
W_NONE, W_CONF, W_DISC, W_VERSION, W_ERROR, W_HTTP = range(6)
R_NONE, R_SESSION, R_MODERN_REF, R_LEGACY_REF = range(4)


def era_why(r, w, fallbacks):
    return r["why"] == w and r["fallbacks"] == fallbacks


def server_eras(err):
    m = re.search(r"loop rc=-?\d+ done=(\d+) .* modern=(\d+) legacy=(\d+) version=(\d+)", err)
    return dict(zip(("done", "modern", "legacy", "version"), map(int, m.groups()))) if m else {}


def ok_run(r, era, probes, inits, text=None, legacy_shape=None):
    good = r["rc"] == OK and r["kind"] == RESULT and r["era"] == era and r["probes"] == probes and r["inits"] == inits
    if text is not None: good = good and text in r["answer"]
    if legacy_shape is True: good = good and '"resultType"' not in r["answer"]
    if legacy_shape is False: good = good and '"resultType":"complete"' in r["answer"]
    return good


# A closed legacy POST stream can be resumed without repeating the tool.
for response in ("ok", "refuse"):
    s = stub("--session", "--resume", response, "--retry-ms", "80")
    r = run(s, "legacy", "call:count:{}")
    observed = stats(s)
    check(f"legacy SSE resume {response}: one POST and one GET with the committed cursor",
          len(r) == 1 and r[0]["rc"] == (OK if response == "ok" else CLOSED) and r[0]["sent"] == 1
          and r[0]["elapsed"] >= 80 and observed["executed_calls"] == 1
          and observed["received"].get("tools/call") == 1 and observed["received"].get("GET") == 1, r)
    s.stop()

for stop, expected in ((0, TIMEOUT), (150, BREAK)):
    s = stub("--session", "--resume", "ok", "--retry-ms", "2000")
    r = run(s, "legacy", "call:count:{}", timeout=500 if not stop else 3000, cancel=stop)
    observed = stats(s)
    check("legacy SSE retry delay respects " + ("cancellation" if stop else "original deadline"),
          len(r) == 1 and r[0]["rc"] == expected and r[0]["sent"] == 1
          and observed["executed_calls"] == 1 and "GET" not in observed["received"], r)
    s.stop()


# ---- ours, dual-era ----
s = posix_server()
r = run(s, "auto", "call:echo:{\"n\":1}", "list", "call:echo:{\"n\":2}")
check("ours dual, auto: three runs, modern, one probe for the call's lifetime, no initialize",
      len(r) == 3 and all(ok_run(x, MODERN, 1, 0, legacy_shape=False) for x in r) and '"n":2' in r[2]["answer"], r)
check("  observed: auto chose modern because server/discover answered, no fallback, the probe 200",
      len(r) == 3 and all(era_why(x, W_DISC, 0) and x["pstatus"] == 200 and x["pcode"] == 0 and x["resets"] == 0 for x in r), r)
r = run(s, "modern", "list", "call:echo:{\"n\":1}")
check("ours dual, modern: no probe, the requests as before", len(r) == 2 and all(ok_run(x, MODERN, 0, 0, legacy_shape=False) for x in r), r)
check("  observed: modern as configured", len(r) == 2 and all(era_why(x, W_CONF, 0) for x in r), r)
r = run(s, "legacy", "call:echo:{\"n\":1}", "list", "call:list_volumes:{}")
check("ours dual, legacy: one initialize, legacy results (no resultType)",
      len(r) == 3 and all(ok_run(x, LEGACY, 0, 1, legacy_shape=True) for x in r) and '"args":{"n":1}' in r[0]["answer"], r)
check("  observed: legacy as configured, not a fallback", len(r) == 3 and all(era_why(x, W_CONF, 0) for x in r), r)
r = run(s, "auto", "call:p_echo:{\"k\":5}")
check("ours dual, auto: a provider's deferred answer", len(r) == 1 and ok_run(r[0], MODERN, 1, 0, '"k":5'), r)
r = run(s, "legacy", "call:p_echo:{\"k\":5}")
check("ours dual, legacy: a provider's deferred answer", len(r) == 1 and ok_run(r[0], LEGACY, 0, 1, '"k":5', legacy_shape=True), r)
err = s.stop()
check("ours dual: server clean", "ERROR: " not in err and "runtime error" not in err, err[-300:])
e = server_eras(err)
# notifications (notifications/initialized) are answered but are not requests: done >= modern + legacy
check("ours dual, server counters: both eras served and counted, none refused for its version",
      e.get("modern", 0) >= 8 and e.get("legacy", 0) >= 7 and e.get("version") == 0 and
      e.get("done", -1) >= e.get("modern", 0) + e.get("legacy", 0), e)

# ---- ours, modern only ----
s = posix_server(nolegacy=True)
r = run(s, "auto", "call:echo:{\"n\":1}", "list")
check("ours modern-only, auto: modern, one probe", len(r) == 2 and all(ok_run(x, MODERN, 1, 0) for x in r), r)
check("  observed: auto chose modern (discovered), no fallback", len(r) == 2 and all(era_why(x, W_DISC, 0) for x in r), r)
r = run(s, "legacy", "call:echo:{\"n\":1}")
check("ours modern-only, legacy: the era refused at initialize (400), the call not sent",
      len(r) == 1 and r[0]["rc"] == ERA and r[0]["status"] == 400 and r[0]["sent"] == 0 and r[0]["inits"] == 1, r)
e = server_eras(s.stop())
check("ours modern-only, server counters: modern only, the one initialize refused for its version, no legacy",
      e.get("modern", 0) >= 3 and e.get("legacy") == 0 and e.get("version") == 1, e)

# ---- the legacy stub: how a legacy server answers the probe ----
for kind in ("400plain", "400json", "404", "405", "200err"):
    for extra in ((), ("--session", "--sse")):
        st = stub("--probe", kind, *extra)
        r = run(st, "auto", "call:echo:{\"text\":\"a\"}", "list", "call:count:{}")
        d = stats(st)
        check(f"stub legacy, probe answered {kind}{' (session, SSE)' if extra else ''}: legacy found once, three runs",
              len(r) == 3 and all(ok_run(x, LEGACY, 1, 1) for x in r) and '"a"' in r[0]["answer"] and '"2"' in r[2]["answer"], r)
        want = {"400plain": (W_HTTP,), "404": (W_HTTP,), "405": (W_HTTP,), "200err": (W_ERROR,), "400json": (W_HTTP,)}[kind]   # 400json: id null, no answer to the probe
        check(f"  observed: a fallback to legacy, reason {kind}, counted once over three runs",
              len(r) == 3 and all(x["why"] in want and x["fallbacks"] == 1 and x["resets"] == 0 for x in r) and
              (r[0]["pcode"] != 0) == (want[0] != W_HTTP), [(x["why"], x["fallbacks"], x["pstatus"], x["pcode"]) for x in r])
        check(f"  probe {kind}{' (session, SSE)' if extra else ''}: one server/discover, one initialize, each call carried out once",
              d["received"].get("server/discover") == 1 and d["received"].get("initialize") == 1 and
              d["received"].get("tools/call") == 2 and d["executed_calls"] == 2, d["received"])
        if extra:
            hs = [h for h in d["headers"] if h["method"] in ("tools/list", "tools/call", "notifications/initialized")]
            check("  legacy requests: MCP-Protocol-Version 2025-11-25, the session echoed, no Mcp-Method, no modern _meta",
                  hs and all(h["version"] == "2025-11-25" and h["session"] and not h["mcp_method"] and not h["meta"] for h in hs), hs[:3])
        st.stop()

for kind, why, status in (("500", "a 500", 500), ("200wrongid", "a mismatched response ID", 200),
                          ("modern32022", "-32022 naming 2026-07-28 only", 400)):
    st = stub("--probe", kind)
    r = run(st, "auto", "call:count:{}")
    d = stats(st)
    check(f"stub, probe answered {why}: the era not found, nothing else sent",
          len(r) == 1 and r[0]["rc"] == ERA and r[0]["sent"] == 0 and r[0]["probes"] == 1 and r[0]["inits"] == 0 and
          list(d["received"]) == ["server/discover"], (r, d["received"]))
    check(f"  observed: no era, no fallback; the probe's status and code kept",
          len(r) == 1 and era_why(r[0], W_NONE, 0) and r[0]["pstatus"] == status, r)
    st.stop()

st = stub("--version", "2025-06-18", "--session")
r = run(st, "auto", "call:echo:{\"text\":\"b\"}")
d = stats(st)
check("stub answering initialize with 2025-06-18: accepted, that version in MCP-Protocol-Version",
      len(r) == 1 and ok_run(r[0], LEGACY, 1, 1, '"b"') and
      all(h["version"] == "2025-06-18" for h in d["headers"] if h["method"] in ("tools/list", "tools/call")), (r, d["headers"][-2:]))
st.stop()
st = stub("--version", "2024-11-05")
r = run(st, "auto", "call:count:{}")
d = stats(st)
check("stub answering initialize with 2024-11-05: refused (ERA), the call not sent",
      len(r) == 1 and r[0]["rc"] == ERA and r[0]["sent"] == 0 and "tools/call" not in d["received"], (r, d["received"]))
st.stop()

st = stub("--session")
r = run(st, "legacy", "call:count:{}", "list")
d = stats(st)
check("stub, mode legacy: no probe at all", len(r) == 2 and all(ok_run(x, LEGACY, 0, 1) for x in r) and "server/discover" not in d["received"], d["received"])
st.stop()

# ---- stale sessions: never a replay ----
st = stub("--session", "--expire-after", "3")
r = run(st, "auto", "call:count:{}", "call:count:{}", "call:count:{}", "list", "list")
d = stats(st)
check("expired session under a tools/call: STALE, sent once and refused (404), not sent again",
      len(r) == 5 and r[1]["rc"] == STALE and r[1]["status"] == 404 and r[1]["kind"] == INVALID, r[:2])
check("  observed: the stale session counted, reason session, HTTP 404; the era still the fallback from the probe",
      len(r) == 5 and r[0]["resets"] == 0 and r[1]["resets"] == 1 and r[1]["rwhy"] == R_SESSION and r[1]["rstatus"] == 404 and
      all(x["fallbacks"] == 1 for x in r), [(x["resets"], x["rwhy"], x["rstatus"], x["why"], x["fallbacks"]) for x in r])
check("  the next run initializes again without a probe, and the call is carried out once",
      len(r) == 5 and ok_run(r[2], LEGACY, 1, 2, '"2"'), r[2:3])
check("  an expired session under a tools/list: initialized again and the list sent again in the same run",
      len(r) == 5 and ok_run(r[4], LEGACY, 1, 3), r[3:])
check("  the server counted: 3 tools/call received, 2 carried out, 1 probe, 3 initialize",
      d["received"].get("tools/call") == 3 and d["executed_calls"] == 2 and d["received"].get("server/discover") == 1 and
      d["received"].get("initialize") == 3, d["received"])
st.stop()

# ---- deadline and cancel during the probe and the handshake ----
st = stub("--slow-probe", "3000")
r = run(st, "auto", "call:count:{}", cancel=300)
check("cancel during the probe: BREAK at once, nothing of the call sent",
      len(r) == 1 and r[0]["rc"] == BREAK and r[0]["sent"] == 0 and r[0]["elapsed"] < 1500, r)
r = run(st, "auto", "call:count:{}", timeout=1000)
check("deadline during the probe: TIMEOUT at the deadline, nothing of the call sent",
      len(r) == 1 and r[0]["rc"] == TIMEOUT and r[0]["sent"] == 0 and 900 <= r[0]["elapsed"] < 2000, r)
check("  the server carried out no call", stats(st)["executed_calls"] == 0)
st.stop()
st = stub("--slow-init", "3000", "--session")
r = run(st, "auto", "call:count:{}", cancel=300)
check("cancel during initialize: BREAK at once, nothing of the call sent",
      len(r) == 1 and r[0]["rc"] == BREAK and r[0]["sent"] == 0 and r[0]["inits"] == 1 and r[0]["elapsed"] < 1500, r)
r = run(st, "legacy", "call:count:{}", timeout=1000)
check("deadline during initialize: TIMEOUT at the deadline, nothing of the call sent",
      len(r) == 1 and r[0]["rc"] == TIMEOUT and r[0]["sent"] == 0 and 900 <= r[0]["elapsed"] < 2000, r)
check("  the server received no tools/call", "tools/call" not in stats(st)["received"], stats(st)["received"])
st.stop()

# ---- the Python SDK 2.3.0 server ----
for flags, what in (((), "stateful, SSE"), (("--stateless", "--json"), "stateless, JSON")):
    ps = Server([py, os.path.join(here, "era_py_server.py"), "{port}", *flags])
    r = run(ps, "auto", "call:echo:{\"text\":\"py\"}", "list")
    check(f"Python SDK server ({what}), auto: modern, one probe", len(r) == 2 and all(ok_run(x, MODERN, 1, 0) for x in r) and '"py"' in r[0]["answer"], r)
    r = run(ps, "legacy", "call:echo:{\"text\":\"py\"}", "list")
    check(f"Python SDK server ({what}), legacy: initialize, then legacy", len(r) == 2 and all(ok_run(x, LEGACY, 0, 1) for x in r), r)
    ps.stop()
ps = Server([py, os.path.join(here, "era_py_server.py"), "{port}", "--idle", "1"])
r = run(ps, "legacy", "call:count:{}", "sleep:2500", "call:count:{}")
check("Python SDK server, legacy, its session expired while idle: initialized again, each call carried out once",
      len(r) == 2 and ok_run(r[0], LEGACY, 0, 1, '"1"') and ok_run(r[1], LEGACY, 0, 2, '"2"'), r)
ps.stop()

# ---- server-everything (TypeScript, legacy, stateful) ----
ts = Server(["node", "node_modules/@modelcontextprotocol/server-everything/dist/index.js", "streamableHttp"], cwd=node_dir, port_env=True)
r = run(ts, "auto", "list", "call:echo:{\"message\":\"ts\"}", "call:get-sum:{\"a\":2,\"b\":3}")
check("server-everything, auto: legacy found once, its tools called",
      len(r) == 3 and all(ok_run(x, LEGACY, 1, 1) for x in r) and "Echo: ts" in r[1]["answer"] and "5" in r[2]["answer"], r)
r = run(ts, "modern", "list")
check("server-everything, modern: not served (no fallback when modern is asked)", len(r) == 1 and r[0]["kind"] != RESULT and r[0]["probes"] == 0, r)
ts.stop()

# ---- a server that changes era under a cached call ----
s = posix_server()
p = s.port
r1 = subprocess.Popen([client, str(p), "auto", "8000", "0", "call:echo:{\"n\":1}", "sleep:3000", "call:count:{}", "call:count:{}"],
                      stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
time.sleep(1.2)
s.stop()
st_stats = os.path.join(scratch, f"stub-{p}.json")
stp = subprocess.Popen([py, os.path.join(here, "era_stub.py"), str(p), st_stats, "--session"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
LIVE.append(stp)
out, err = r1.communicate(timeout=60)
lines = [l for l in out.splitlines() if l.startswith("step=")]
d = json.load(open(st_stats))
stp.terminate(); stp.wait()
check("cached modern, the server now legacy-only: no tools/call replayed, the era found again by a probe",
      len(lines) == 3 and "rc=0" in lines[0] and d["executed_calls"] <= 2 and d["received"].get("server/discover", 0) >= 1 and
      "rc=0" in lines[2] and "era=2" in lines[2], (lines, d["received"]))
check("  every tools/call it received was carried out once (none refused and resent)",
      d["received"].get("tools/call", 0) == d["executed_calls"], d["received"])

# ---- and the other way: a call that found legacy, the server now modern-only ----
st = stub("--session")
p = st.port
r1 = subprocess.Popen([client, str(p), "auto", "8000", "0", "call:count:{}", "sleep:3000", "list", "call:list_volumes:{}"],
                      stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
time.sleep(1.2)
st.stop()
srv = subprocess.Popen([posix, str(p), "30000"], env=dict(os.environ, NOLEGACY="1"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
out, err = r1.communicate(timeout=60)
srv.terminate(); srv.wait()
lines = [l for l in out.splitlines() if l.startswith("step=")]
check("cached legacy, the server now modern-only: the list refused, the era probed again in the same run, then modern",
      len(lines) == 3 and "era=2" in lines[0] and "rc=0" in lines[1] and "era=1" in lines[1] and "probes=2" in lines[1] and
      "rc=0" in lines[2] and "volumes" in lines[2], lines)

print(f"{fails} failures")
sys.exit(fails != 0)
