#!/usr/bin/env python3
"""o6watch_host.py - ISSUE-0024 O6 on hosted AROS, beside tests/aros/o6watch.script (AROS_HOST_TAP=1).

The host publishes MCP instances with its own Avahi (avahi-publish, _agents._tcp subtype _mcp, TXT as
the draft) and withdraws them; AROS follows with mcpdiscover WATCH (mcp_watch over McpFindRun, 32
entries). Checked from SYS:out/watch.log as it grows:
- the AROS TLS endpoint and a host instance added, each once, as https URLs keyed by address;
- a second name for the same endpoint adds nothing; withdrawing one of the two names removes nothing;
- withdrawing the last name removes it;
- 40 host instances: the table holds 32, the rest DROPPED and counted, no churn while published;
  all withdrawn: all removed;
- the AROS endpoint stopped (goodbye): removed; mcpserver contacted by nobody;
- Ctrl-C stops the watch promptly (stop_ms); no failed run.
Publishers are killed by PID.

O6_M68K=1 (tests/aros/o6m68k.script): no AROS endpoint (no TLS on that image); the waits scaled by
O6_SCALE (default 3); `measure-full` touched once the table is full, for the script's Avail; memory
read from mem-*.txt and reported."""
import os, re, signal, subprocess, sys, time

OUT = os.environ["AROS_OUT"]
M68K = os.environ.get("O6_M68K") == "1"
SCALE = float(os.environ.get("O6_SCALE", "3" if M68K else "1"))
VER = "2025-11-25"
fails = n = 0
procs = {}


def check(what, ok, info=""):
    global fails, n
    n += 1
    fails += not ok
    print(("PASS " if ok else "FAIL ") + what + ("" if ok else ": " + str(info)[:300]), flush=True)


def log(name="watch"):
    try:
        return open(os.path.join(OUT, name + ".log"), errors="replace").read()
    except OSError:
        return ""


def lines(kind, key=None):
    out = []
    for l in log().splitlines(True):
        if not l.endswith("\n"):         # a line still being written
            continue
        f = l.split()
        if len(f) > 1 and f[0] == kind and (key is None or f[1] == key):
            out.append(l.rstrip("\n"))
    return out


def wait(pred, timeout):
    end = time.monotonic() + timeout * SCALE
    while time.monotonic() < end:
        if pred():
            return True
        time.sleep(0.3)
    return pred()


def publish(name, port):
    p = subprocess.Popen(["avahi-publish", "-s", "--subtype", "_mcp._sub._agents._tcp", name, "_agents._tcp", str(port),
                          "txtvers=1", "proto=mcp", "path=/mcp", "proto-ver=" + VER],
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    procs[name] = p


def withdraw(name):
    p = procs.pop(name)
    p.send_signal(signal.SIGTERM)       # avahi-publish withdraws (goodbye) on exit
    p.wait(10)


def runs():
    m = re.findall(r"^WATCH runs .*", log(), re.M)
    return m


def nap(s):
    time.sleep(s * SCALE)


def free_mem(name):
    """Avail's total free (the last number of its 'Total' line), or None."""
    try:
        t = open(os.path.join(OUT, name), errors="replace").read()
    except OSError:
        return None
    for l in t.splitlines():
        if l.lower().startswith("total"):
            nums = [int(x) for x in re.findall(r"\d+", l)]
            return nums[0] if nums else None      # Available
    return None


def touch(name):
    open(os.path.join(OUT, name), "w").close()


def main():
    AROS = "https://192.168.166.2:8765/mcp"
    HOST1 = "https://192.168.166.1:9101/mcp"
    ok = wait(lambda: "WATCH started" in log(), 60)
    check("mcpdiscover WATCH started on AROS (32 entries)", ok and "max 32" in log() and "WATCH started\n" in log(), log()[:200])
    if not M68K:
        check("the AROS TLS endpoint added, keyed https://address:port/path", wait(lambda: lines("ADDED", AROS), 40), log()[-400:])
        a = lines("ADDED", AROS)
        check("  with its announced name and host (arosbox.local)", bool(a) and '"AROS O6"' in a[0] and "host arosbox.local" in a[0], a)
    own = 0 if M68K else 1

    publish("Host O6 one", 9101)
    check("a host instance added", wait(lambda: lines("ADDED", HOST1), 40), log()[-400:])
    publish("Host O6 alias", 9101)
    nap(14)                      # a few runs
    check("a second name for the same endpoint: no second entry",
          len(lines("ADDED", HOST1)) == 1 and not lines("REMOVED", HOST1), lines("ADDED", HOST1) + lines("REMOVED", HOST1))
    withdraw("Host O6 one")
    nap(14)
    check("one of its two names withdrawn: still kept (the other is seen)", not lines("REMOVED", HOST1), lines("REMOVED", HOST1))
    withdraw("Host O6 alias")
    check("the last name withdrawn: removed", wait(lambda: lines("REMOVED", HOST1), 30), log()[-400:])

    keys = [f"https://192.168.166.1:{9200 + i}/mcp" for i in range(40)]
    t0 = time.monotonic()
    for i in range(40):
        publish(f"Host O6 many {i:02d}", 9200 + i)
    room = 32 - own
    full = wait(lambda: len(set(l.split()[1] for l in lines("ADDED") if l.split()[1] in keys)) >= room, 120)
    print(f"OBS {room} of 40 added in {time.monotonic() - t0:.1f} s", flush=True)
    check(f"40 host instances: the table fills ({own} own + {room} host entries = 32)", full, len(lines("ADDED")))
    check("  the rest DROPPED (said, and counted)", wait(lambda: lines("DROPPED"), 30), log()[-300:])
    nap(20)
    added = [l.split()[1] for l in lines("ADDED") if l.split()[1] in keys]
    churn = [k for k in set(added) if added.count(k) > 1] + [l for l in lines("REMOVED") if l.split()[1] in keys]
    check("  while published: no entry removed and added again (no churn)", not churn, churn[:4])
    check("  never more than 32 entries added and not removed", len(set(added)) <= room, len(set(added)))
    if M68K:
        touch("measure-full")
        wait(lambda: os.path.exists(os.path.join(OUT, "stage.full-measured")), 30)
    for i in range(40):
        withdraw(f"Host O6 many {i:02d}")
    gone = wait(lambda: all(lines("REMOVED", k) for k in set(added)), 60)
    check("all 40 withdrawn: every kept host entry removed", gone, [k for k in set(added) if not lines("REMOVED", k)][:4])
    nap(12)                      # the dropped ones that took freed slots, if any, go too
    after = {l.split()[1] for l in lines("ADDED") if l.split()[1] in keys}
    check("  and none left over", all(len(lines("ADDED", k)) == len(lines("REMOVED", k)) for k in after),
          [k for k in after if len(lines("ADDED", k)) != len(lines("REMOVED", k))][:4])

    if not M68K:
        touch("stop-server")
        check("the AROS endpoint stopped (goodbye): removed", wait(lambda: lines("REMOVED", AROS), 40), log()[-400:])
    touch("stop-watch")
    ok = wait(lambda: os.path.exists(os.path.join(OUT, "all-done")) and runs() and "runs" in runs()[-1], 60)
    s = runs()[-1] if runs() else ""
    print("OBS", s, flush=True)
    m = re.search(r"runs (\d+) failed (\d+) count (\d+) cap (\d+) dropped (\d+) lost (\d+) last (-?\d+) stop_ms (\d+)", s)
    check("the watch summary printed after Ctrl-C", ok and m is not None, s)
    if m:
        r, f, c, cap, dr, lost, last, stop = map(int, m.groups())
        check("  no failed run, no event lost", f == 0 and lost == 0, s)
        check("  the table empty at the end, cap 32, drops counted", c == 0 and cap == 32 and dr > 0, s)
        check("  stopped within 1 s of Ctrl-C (the run under way cancelled)", stop <= 1000, stop)
    if M68K:
        b, w, f, a = (free_mem(f"mem-{x}.txt") for x in ("base", "watch", "full", "after"))
        print(f"OBS free memory: base {b}, watching {w}, table full {f}, after stop {a}", flush=True)
        if None not in (b, w, f, a):
            print(f"OBS free memory below base (Avail FLUSH): watching {b - w}, table full {b - f}, after the watch ended {b - a} bytes", flush=True)
        check("memory measured at the four points (Avail)", None not in (b, w, f, a), (b, w, f, a))
        mm = re.search(r"^WATCH mem .*", log(), re.M)
        print("OBS", mm.group(0) if mm else "no WATCH mem line", flush=True)
        check("the watch's own memory figures printed (AvailMem in the process)", mm is not None)
    else:
        srv = log("server")
        print("OBS server:", " | ".join(srv.strip().splitlines()[-3:])[:400], flush=True)
        check("nothing discovered was contacted: no TLS handshake at the AROS endpoint", re.search(r"handshakes 0\b", srv) is not None, srv[-300:])
    print(f"{n - fails} passed, {fails} failed", flush=True)
    return 1 if fails else 0


# SIGTERM ends like an exception, so that finally withdraws the announcements
signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))


try:
    rc = main()
finally:
    for p in procs.values():
        p.send_signal(signal.SIGTERM)
sys.exit(rc)
