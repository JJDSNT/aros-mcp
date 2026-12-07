#!/usr/bin/env python3
"""ISSUE-0024 O7 diagnosis (tests/aros/ocapp7rep.script): waits for the AROS side's repeated app
runs and reports each run's rc. Run by run_aros_host.sh with CHECK=app_rep_check.py."""
import os
import re
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aros_check as ac  # noqa: E402


def main():
    end = time.monotonic() + 560
    while time.monotonic() < end and not os.path.exists(os.path.join(ac.OUT, "all-done")):
        time.sleep(2)
    try:
        t = open(os.path.join(ac.OUT, "rep.out"), encoding="latin-1").read()
    except OSError:
        t = ""
    runs = re.findall(r"^run (\d+) rc (\d+)", t, re.M)
    for n, rc in runs:
        ac.obs(f"run {n}", f"rc {rc}")
    ac.check("all 12 runs ended with rc 0", len(runs) == 12 and all(rc == "0" for _, rc in runs), runs)
    print(f"{ac.results['pass']} passed, {ac.results['fail']} failed")
    return 1 if ac.results["fail"] else 0


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda n, f: sys.exit(128 + n))
    sys.exit(main())
