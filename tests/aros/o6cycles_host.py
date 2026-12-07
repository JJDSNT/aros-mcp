#!/usr/bin/env python3
"""o6cycles_host.py - ISSUE-0024 O6 on m68k, beside tests/aros/o6cycles.script (AROS_HOST_TAP=1).

The host publishes 40 MCP instances with its Avahi and keeps them, unchanged, while AROS runs
`mcpdiscover WATCH 40` eight times in a row, each to its end, with `Avail FLUSH` before the first and
after each. Criterion, fixed before the run: memory is stable if, over cycles 2 to 8, the free
memory after a cycle spreads less than 16 KB and its least-squares slope is above -2 KB per cycle
(one watch's start figure is 108 KB: cumulative growth of that order would be plain). Cycle 1 is
apart: it loads what stays resident. Each cycle must also have filled its table (count 32), dropped
the rest, failed no run and lost no event. Publishers are killed by PID."""
import os, re, signal, subprocess, sys, time

OUT = os.environ["AROS_OUT"]
CYCLES = 8
fails = n = 0
procs = []


def check(what, ok, info=""):
    global fails, n
    n += 1
    fails += not ok
    print(("PASS " if ok else "FAIL ") + what + ("" if ok else ": " + str(info)[:300]), flush=True)


def rd(name):
    try:
        return open(os.path.join(OUT, name), errors="replace").read()
    except OSError:
        return ""


def free(name):
    m = re.search(r"^total\s+(\d+)", rd(name), re.M | re.I)
    return int(m.group(1)) if m else None


def wait(pred, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if pred():
            return True
        time.sleep(0.5)
    return pred()


def main():
    for i in range(40):
        procs.append(subprocess.Popen(["avahi-publish", "-s", "--subtype", "_mcp._sub._agents._tcp", f"Host O6 cyc {i:02d}", "_agents._tcp",
                                       str(9300 + i), "txtvers=1", "proto=mcp", "path=/mcp", "proto-ver=2025-11-25"],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    time.sleep(3)
    open(os.path.join(OUT, "published"), "w").close()
    ok = wait(lambda: os.path.exists(os.path.join(OUT, "cycles-done")), 900)
    check(f"{CYCLES} cycles of mcpdiscover WATCH ran to their end", ok, sorted(f for f in os.listdir(OUT) if f.startswith("stage.")))
    log = rd("watch.log")
    parts = re.split(r"^CYCLE (\d+)\s*$", log, flags=re.M)[1:]
    cyc = {int(parts[k]): parts[k + 1] for k in range(0, len(parts), 2)}
    rows = []
    for c in range(1, CYCLES + 1):
        t = cyc.get(c, "")
        s = re.search(r"^WATCH runs (\d+) failed (\d+) count (\d+) cap (\d+) dropped (\d+) lost (\d+)", t, re.M)
        m = re.search(r"^WATCH mem start (-?\d+) peak (-?\d+) kept_after_stop (-?\d+)", t, re.M)
        rows.append((c, s.groups() if s else None, m.groups() if m else None, free(f"mem-c{c}.txt")))
    base = free("mem-c0.txt")
    print(f"OBS base free (Avail FLUSH before cycle 1): {base}", flush=True)
    for c, s, m, f in rows:
        print(f"OBS cycle {c}: summary runs/failed/count/cap/dropped/lost {s}; in process start/peak/kept {m}; "
              f"free after {f}, below base {base - f if base and f else None}", flush=True)
    good = [r for r in rows if r[1] and int(r[1][1]) == 0 and int(r[1][2]) == 32 and int(r[1][4]) > 0 and int(r[1][5]) == 0]
    check("every cycle filled its table (32), dropped the rest, failed no run, lost no event", len(good) == CYCLES,
          [r[0] for r in rows if r not in good])
    check("every cycle's start figure the same", len({r[2][0] for r in rows if r[2]}) == 1 and all(r[2] for r in rows), [r[2] for r in rows])
    fr = [(c, f) for c, s, m, f in rows if f is not None and c >= 2]
    check("free memory measured after every cycle", base is not None and len(fr) == CYCLES - 1, fr)
    if len(fr) >= 3:
        xs, ys = [c for c, _ in fr], [f for _, f in fr]
        mx, my = sum(xs) / len(xs), sum(ys) / len(ys)
        slope = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)
        spread = max(ys) - min(ys)
        print(f"OBS cycles 2-{CYCLES}: spread {spread} bytes, slope {slope:.0f} bytes per cycle; cycle 1 below base {base - rows[0][3] if rows[0][3] else None}", flush=True)
        check("stable: over cycles 2 to 8 the spread is under 16 KB", spread < 16384, spread)
        check("stable: no cumulative growth (slope above -2 KB per cycle)", slope > -2048, round(slope))
    print(f"{n - fails} passed, {fails} failed", flush=True)
    return 1 if fails else 0


# SIGTERM ends like an exception, so that finally withdraws the announcements
signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))


try:
    rc = main()
finally:
    for p in procs:
        p.send_signal(signal.SIGTERM)
    for p in procs:
        try:
            p.wait(10)
        except subprocess.TimeoutExpired:
            p.kill()
    open(os.path.join(OUT, "stop"), "w").close()
sys.exit(rc)
