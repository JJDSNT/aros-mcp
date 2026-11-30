#!/usr/bin/env python3
"""Independent checks of the host build.
usage: differential.py BUILD_DIR JSONTESTSUITE_DIR"""
import sys, os, subprocess, random
from fractions import Fraction

# Deliberate: duplicate keys are ambiguous between components, so refused.
STRICTER = {"y_object_duplicated_key.json", "y_object_duplicated_key_and_value.json"}
cli = os.path.join(sys.argv[1], "json_cli")
run = lambda b: subprocess.run([cli], input=b, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True).stdout.decode().split()
bad = 0

d = os.path.join(sys.argv[2], "test_parsing")
tally = {}
for f in sorted(os.listdir(d)):
    v = run(open(os.path.join(d, f), "rb").read())[0]
    tally[f[0], v] = tally.get((f[0], v), 0) + 1
    if (f[0] == "y" and (v != "OK") != (f in STRICTER)) or (f[0] == "n" and v == "OK"):
        print("DIFF", f, v)
        bad += 1
print("JSONTestSuite", {f"{k[0]}:{k[1]}": n for k, n in sorted(tally.items())})

random.seed(1)
N = 3000
for _ in range(N):
    dig = lambda n: "".join(random.choice("0001259") for _ in range(random.randint(1, n)))
    s = random.choice(["", "-"]) + (str(int(dig(random.choice([3, 21])))))
    if random.random() < .6: s += "." + dig(random.choice([3, 21]))
    if random.random() < .6: s += random.choice("eE") + random.choice(["", "+", "-"]) + str(random.randint(0, 25))
    f = Fraction(s)
    if f.denominator != 1: want = ["1"]
    elif f > 2**63 - 1: want = ["2"]
    elif f < -2**63: want = ["3"]
    else: want = ["0", str(int(f))]
    got = run(s.encode())[1:]
    if got[:len(want)] != want:
        print("INT", s, want, got)
        bad += 1
print("integers", N)
sys.exit(bad != 0)
