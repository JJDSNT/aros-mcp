#!/usr/bin/env python3
"""The same trial for the models of ADR 011: trial.py C|D|A RUNNER BIN_DIR WORK [--m68k] [--lib]
C: both providers linked into one endpoint; D: loaded into it; A: each an endpoint of its
own. Runs the script on AROS and compares every answer with what is expected, the same
for all three. --lib: BIN_DIR holds the programs built through mcp.library (ISSUE-0012 L3),
and the library is put in LIBS: first; nothing expected changes."""
import json, os, re, subprocess, sys
model, runner, bins, work = sys.argv[1:5]
M68K = "--m68k" in sys.argv
LIB = "--lib" in sys.argv
CP, RP = (8768, 8769) if model == "A" else (8768, 8768)
W = (lambda n: n * 2 if n < 6 else n + 9) if M68K else (lambda n: n)
L, expect = [], {}
def do(s): L.append(s)
def wait(n): do(f"Wait {W(n)}")
# What each call may take inside the endpoint, in ms, whatever the script is given to finish
# (--timeout is the harness's): a call that makes no progress fails here, and a longer
# harness cannot hide it. m68k emulated is given 2 s more.
NOW, LIMIT, KNOWN = (0, 1500), (3500, 5500), (3000, 4000)       # at once; run_ms 4000; 7/8 of it
bounds = {}
def call(tag, port, tool, args="", want=None, bg=False, within=None):
    if want is not None: bounds[tag] = within or (LIMIT if want == TIME else NOW)
    a = ' "' + args.replace('"', '*"') + '"' if args else ""
    do(("Run >SYS:out/%s.log C:mcpcall" if bg else "C:mcpcall >SYS:out/%s.log") % tag + f" 127.0.0.1 {port} /mcp tools/call {tool}{a}")
    if want: expect[tag] = want
def cmd(tag, c, want): call(tag, RP, "app_command", json.dumps({"command": c}), want)
def both(sig):
    for n in ("1", "2") if model == "A" else ("1",): do(f"Break $h{n} {sig}")
def up(tag, port2="TWOHOST"):
    if model == "A":
        do(f"Run >SYS:out/{tag}1.log C:camdsrv C camd {CP}")
        do(f"Run >SYS:out/{tag}2.log C:rexxsrv C rexx {RP} {port2}")
    else: do(f"Run >SYS:out/{tag}1.log C:provhost {model} both {CP} {port2}")
    wait(3)
    if model == "A":
        do("Status >ENV:h1 COMMAND=C:camdsrv"); do("Status >ENV:h2 COMMAND=C:rexxsrv")
    else: do("Status >ENV:h1 COMMAND=C:provhost")
GONE, TIME, NOT = "went away", "not answer in time", "not accepting"
if LIB: do("Copy C:mcp.library LIBS:")
do("SetEnv MCP_ELAPSED 1")
do("Execute SYS:System/Network/AROSTCP/S/startnet")
if M68K: do("Delete DEVS:Midi/#? QUIET FORCE")
wait(7)
do("Run >SYS:out/host.log C:rexxhost")
if model == "A":
    do("Copy C:provhost C:camdsrv"); do("Copy C:provhost C:rexxsrv")      # Status finds a program by name
up("p")
call("01-clusters", CP, "midi_clusters", "", '"total":')
cmd("02-version", "VERSION", '"result":"twohost 1.0"')
cmd("03-rc10", "NOSUCH", '"error\\":\\"error')
cmd("04-notlisted", "KILL", "not in enum")
call("05-nothing", CP, "midi_wait", '{"ms":700}', '"event":"none"')
call("06-note", CP, "midi_wait", '{"ms":3500}', '"event":"note 60 velocity 64"', bg=True, within=(0, 3400))
do("Wait 1"); do("C:sendmidi"); wait(1)
call("07-toolong", CP, "midi_wait", '{"ms":600000}', '"event":"none"', within=KNOWN)         # it knows the limit
do("SetEnv MCP_TIMEOUT 1500")
call("07-left", CP, "midi_wait", '{"ms":600000}', "FAILED: timeout", within=(1400, 2500))            # the client goes
do("UnSetEnv MCP_TIMEOUT"); do("Wait 1")
call("07-told", CP, "midi_waiting", "", '"waiting":0')                              # told, long before its own limit
call("08-after", CP, "midi_wait", '{"ms":300}', '"event":"none"')
cmd("09-slow", "SLOW", TIME); wait(4)
cmd("10-afterslow", "VERSION", "twohost 1.0")
cmd("11-keep1", "KEEP", TIME); cmd("12-keep2", "KEEP", TIME)
cmd("13-refused", "VERSION", NOT)
call("14-camd-served", CP, "midi_clusters", "", '"total":')
do("Status >ENV:rh COMMAND=C:rexxhost"); do("Break $rh D"); wait(1)
cmd("15-back", "VERSION", "twohost 1.0")
# the provider is asked to go while the application has a message
call("16-hold", CP, "midi_wait", '{"ms":600000}', "none", bg=True, within=KNOWN)
cmd("17-keep", "KEEP", TIME)
both("D"); wait(2)
cmd("18-closing", "VERSION", "Unknown tool")
do("Break $rh D"); wait(2)
both("E"); wait(2)
cmd("19-again", "VERSION", "twohost 1.0")
call("20-again", CP, "midi_wait", '{"ms":300}', '"event":"none"')
for k in range(3):
    both("D"); wait(1); both("E"); wait(1)
cmd("21-cycles", "VERSION", "twohost 1.0")
both("C"); wait(3)
do("Status >SYS:out/22-ended.log")
# an application that goes with the message, and the system's own ARexx port
up("q")
cmd("23-die", "DIE", TIME)
cmd("24-noport", "VERSION", "is not there")
both("C"); wait(5)
do("Status >SYS:out/25-stays.log")
up("r", "AROSTCP")
cmd("26-hostname", "HOSTNAME", '"result":"'); cmd("27-bad", "BAD", "warning"); cmd("28-kill", "KILL", "not in enum")
os.makedirs(work, exist_ok=True)
open(work + ".script", "w").write("\n".join(L) + "\n")
t = "900" if M68K else "190"
print(subprocess.run([sys.executable, runner, work, work + ".script", bins, "--timeout", t], capture_output=True, text=True).stdout.strip())
bad = late = 0
took = []
for tag, w in expect.items():
    try: got = open(f"{work}/out/{tag}.log", encoding="latin1").read()
    except OSError: got = "(no file)"
    ok = w in got
    m = re.search(r"ELAPSED (\d+)", got)
    ms = int(m.group(1)) if m else -1
    lo, hi = bounds[tag]
    slow = not lo <= ms <= hi + (2000 if M68K else 0)
    took.append((tag, ms))
    late += slow
    if slow: print("  PROGRESS", tag, ms, "ms, allowed", (lo, hi))
    bad += not ok
    if not ok: print("  DIFFERS", tag, "want", w, "got", got[:200])
print(f"model {model}: {len(expect)} answers, {bad} differ, {late} outside their time")
print("ms:", " ".join(f"{t[:2]}={v}" for t, v in took))
# Cancellation, recovery and ownership as the providers themselves counted them.
text = "".join(open(f"{work}/out/{f}", encoding="latin1").read() for f in sorted(os.listdir(work + "/out")) if re.match(r"p[12]\.log", f))
seen = [re.findall(rf"{n}: ended; gave up (\d+), late (\d+)", text) for n in ("camd", "rexx")]
want = [[("1", "1")] + [("0", "0")] * 4, [("0", "4")] + [("0", "0")] * 4]
print("gave up, late:", "as expected" if seen == want else f"DIFFER {seen}")
held = re.findall(r"(camd|rexx): asked to end, (\d) held, (\d) lent", text)
first = {n: (h, l) for n, h, l in reversed(held)}
print("held when asked to end:", "as expected" if first == {"camd": ("0", "0"), "rexx": ("1", "1")} else f"DIFFER {first}")
bad += seen != want or first != {"camd": ("0", "0"), "rexx": ("1", "1")}
running = lambda f: len(re.findall(r"provhost|camdsrv|rexxsrv", open(f"{work}/out/{f}", encoding="latin1").read()))
n1, n2 = running("22-ended.log"), running("25-stays.log")
print(f"left running after the end: {n1} (want 0); after an application went with a message: {n2} (want 1)")
bad += n1 != 0 or n2 != 1
for f in sorted(os.listdir(work + "/out")):
    if re.match(r"[pqr][12]|16", f): print("---", f); print(open(f"{work}/out/{f}", encoding="latin1").read()[:900])
sys.exit(bad + late != 0)
