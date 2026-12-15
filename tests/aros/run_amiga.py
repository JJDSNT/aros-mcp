#!/usr/bin/env python3
"""The m68k counterpart of run_hosted.py: an emulated A3000 (Amiberry) in a
private network namespace with a tap link; same arguments.

Environment: AROS_IMAGE (amiga-m68k .../AROS), AMIGA_ROM, AMIGA_EXTROM, AMIBERRY,
AMIGA_A2065 (SANA-II driver file), AMIGA_CPU (68030), AMIGA_FAST_MB (8),
AMIGA_MB_MB (motherboard RAM, 8), AMIGA_SPEED (max or real).

Progress, not a long timeout, decides when to give up (docs/test-benches.md, "m68k: staged runs"):
- `boot` is marked when User-Startup runs the script: Amiberry's boot time, kept apart from the
  programs' time.
- Every file the script or a program creates or changes in SYS:out is progress, and so is the
  host command's log (WORKDIR/host.log) growing. Each is printed at
  once with its time since start and since boot (`[  41.2s boot+12.0s] stage.ssl-main`), and all
  are kept in WORKDIR/stages.txt.
- --boot-timeout S (default 150): no boot by then is a stalled run.
- --stall S (default 60): no progress for S seconds after boot is a stalled run.
- --stage NAME=S (repeatable): after progress NAME, allow S seconds instead (a long wait that the
  script knows about, as a host phase); justify each such value from a run that showed progress.
- --timeout S stays as the hard cap of the whole run.
A stalled run stops Amiberry at once, prints STALLED with the last progress, and exits 5."""
import os, sys, shutil, subprocess, time, signal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import guest_overlay

# AROS_HOST_TAP=1: no private namespace; the persistent tap of tools/host-tap.sh in the host's own
# namespace, where Avahi and agents see it. Amiberry finds it in the host's /sys.
HOSTTAP = os.environ.get("AROS_HOST_TAP") == "1"
if not HOSTTAP and os.environ.get("AROS_NS") != "1":
    os.environ["AROS_NS"] = "1"
    os.execvp("unshare", ["unshare", "-Urnm", sys.executable] + sys.argv)
argv, host = sys.argv[1:], []
if "--" in argv:
    k = argv.index("--"); argv, host = argv[:k], argv[k + 1:]
def opt(name, d):
    if name in argv:
        k = argv.index(name); v = argv[k + 1]; del argv[k:k + 2]; return v
    return d
nogate = "--no-gate" in argv
if nogate: argv.remove("--no-gate")
gate = opt("--gate", "192.168.166.2:8765")
timeout, trigger = float(opt("--timeout", 300)), opt("--trigger", "go")
boot_to, stall = float(opt("--boot-timeout", 150)), float(opt("--stall", 60))
stage_to = {}
while "--stage" in argv:
    n, v = opt("--stage", "").split("=")
    stage_to[n] = float(v)
work, script, bins = argv
# A host command runs only after one valid MCP transaction with AROS (tests/aros/gate.py):
# without it, a run where the host never reached AROS could pass on silence. --no-gate only
# for a peer that must start before any server answers, and it must then fail on silence itself.
if host and not nogate:
    host = [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "gate.py"), gate, "--"] + host
E = os.environ.get
if HOSTTAP:
    if subprocess.run(["ip", "link", "show", "aros0"], capture_output=True).returncode:
        sys.exit("AROS_HOST_TAP=1 but no aros0: run tools/host-tap.sh up")
else:
  for c in (["ip", "tuntap", "add", "dev", "aros0", "mode", "tap"], ["ip", "addr", "add", "192.168.166.1/24", "dev", "aros0"],
            ["ip", "link", "set", "aros0", "up"], ["ip", "link", "set", "lo", "up"],
            ["ip", "route", "add", "224.0.0.0/4", "dev", "aros0"]):
      subprocess.run(c, check=True)
# Amiberry uses its TAP backend, as on the aros-matter bench, only when it finds
# /sys/class/net/aros0/tun_flags; otherwise it falls back to pcap, which gives the tap no
# carrier and injects AROS's frames where the host's stack never sees them (the host then
# cannot reach AROS at all). In this namespace /sys is the host's: mount our own.
# Procedure and history: docs/test-benches.md.
if not HOSTTAP: subprocess.run(["mount", "-t", "sysfs", "sysfs", "/sys"], check=True)
shutil.rmtree(work, ignore_errors=True)
os.makedirs(work)
# The guest is an overlay of the image (guest_overlay.py), never a copy.
sysd, gmode = guest_overlay.compose(os.environ["AROS_IMAGE"], os.path.abspath(work))
out = sysd + "/out"; os.makedirs(out)
for f in os.listdir(bins):
    if os.path.isfile(os.path.join(bins, f)): shutil.copy2(os.path.join(bins, f), sysd + "/C/" + f)
# aros-matter B90 (Intuition, PR #2437 open): on ECS the 32-pixel pointer of pointer.prefs is
# refused, and when IPrefs applies it before any screen exists the old pointer is freed while
# shown; the memory corruption kills the system early, in varied forms. Without the file 5 of 5
# boots were good there. Kept with AMIGA_KEEP_POINTER_PREFS=1. See docs/test-benches.md.
if E("AMIGA_KEEP_POINTER_PREFS") != "1":
    for d in ("Prefs/Env-Archive/SYS", "Prefs/Env-Archive/Sys"):
        if os.path.exists(f"{sysd}/{d}/pointer.prefs"): os.remove(f"{sysd}/{d}/pointer.prefs")
os.makedirs(sysd + "/Devs/Networks", exist_ok=True)
shutil.copy2(os.environ["AMIGA_A2065"], sysd + "/Devs/Networks/a2065.device")
with open(sysd + "/System/Network/AROSTCP/db/interfaces", "a") as f:
    f.write("\neth0 DEV=DEVS:Networks/a2065.device UNIT=0 IP=192.168.166.2 NETMASK=255.255.255.0 UP\n")
open(sysd + "/S/mcp-run", "wb").write(b"FailAt 21\nEcho >SYS:out/boot x\n" + open(script, "rb").read() + b"\nEcho >SYS:out/done.log done\n")
open(sysd + "/S/User-Startup", "w").write("Run >NIL: Execute S:mcp-run\n")
fast, cpu, speed = int(E("AMIGA_FAST_MB", "8")), E("AMIGA_CPU", "68030"), E("AMIGA_SPEED", "max")
cmd = ["xvfb-run", "-a", os.environ["AMIBERRY"], "--log", "-G", "-r", os.environ["AMIGA_ROM"], "-K", os.environ["AMIGA_EXTROM"],
       "--model", "A3000", "-s", f"cpu_type={cpu}", "-s", f"cpu_model={cpu}", "-s", f"cpu_speed={speed}",
       "-s", "cpu_compatible=" + ("true" if speed == "real" else "false"), "-s", "chipmem_size=4",
       "-s", f"fastmem_size={fast}" if fast <= 8 else f"z3mem_size={fast}", "-s", f"a3000mem_size={E('AMIGA_MB_MB', '8')}",
       "-s", "a2065=aros0", "-s", "sound_output=none", "-s", f"filesystem2=rw,DH0:System:{sysd},10"]
home = os.path.abspath(work) + "/home"; os.makedirs(home)
p = subprocess.Popen(cmd, stdout=open(work + "/amiberry.log", "wb"), stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                     start_new_session=True, env={**os.environ, "HOME": home})
t0, hostrc, hp = time.time(), None, None

def stop_all(signum, frame):
    """SIGTERM or SIGINT: Amiberry's session and the host command go too (a killed runner once left
    both running, and the emulator wrote into the next run's directory by its path)."""
    try: os.killpg(p.pid, signal.SIGKILL)
    except ProcessLookupError: pass
    if hp and hp.poll() is None:
        hp.send_signal(signal.SIGTERM)     # the host command cleans up after itself (publishers)
        try: hp.wait(15)
        except subprocess.TimeoutExpired: hp.kill()
    sys.exit(128 + signum)
signal.signal(signal.SIGTERM, stop_all)
signal.signal(signal.SIGINT, stop_all)
halted = None
seen, tboot, last, lastname, stalled = {}, None, None, None, None
stages = open(work + "/stages.txt", "w")
def progress():
    """New or changed files in SYS:out, printed at once with their times."""
    global tboot, last, lastname
    try: names = sorted(os.listdir(out), key=lambda n: os.stat(f"{out}/{n}").st_mtime)
    except OSError: return
    names = [f"../{n}" for n in ("host.log",) if os.path.exists(f"{out}/../../{n}")] + names
    now = time.time()
    for n in names:
        path = f"{out}/../../{n[3:]}" if n.startswith("../") else f"{out}/{n}"
        try: st = os.stat(path); key = (st.st_mtime, st.st_size)
        except OSError: continue
        if seen.get(n) == key: continue
        seen[n] = key
        if n == "boot" and tboot is None: tboot = now
        rel = f"boot+{now - tboot:6.1f}s" if tboot else "before boot"
        line = f"[{now - t0:7.1f}s {rel}] {n} ({key[1]} bytes)"
        print(line, flush=True); stages.write(line + "\n"); stages.flush()
        last, lastname = now, n
def halt_line():
    # Amiberry stays up with the CPU halted (a crash of AROS): no need to wait for the timeout.
    try:
        for ln in open(work + "/amiberry.log", "rb").read().splitlines()[-40:]:
            if b"CPU halted" in ln: return ln.decode("latin1").strip()
    except OSError: pass
    return None
while time.time() - t0 < timeout and p.poll() is None and not os.path.exists(out + "/done.log"):
    if int(time.time() - t0) % 5 == 0 and (halted := halt_line()): break
    progress()
    now = time.time()
    if tboot is None and now - t0 > boot_to:
        stalled = f"no boot after {boot_to:.0f} s (User-Startup never ran the script)"; break
    allow = stage_to.get(lastname, stall)
    if tboot is not None and now - last > allow:
        stalled = f"no progress for {allow:.0f} s after {lastname} (at {last - t0:.1f} s, boot+{last - tboot:.1f} s)"; break
    if host and hp is None and os.path.exists(f"{out}/{trigger}"):
        hp = subprocess.Popen(host, env={**os.environ, "AROS_OUT": out}, stdout=open(work + "/host.log", "wb"), stderr=subprocess.STDOUT)
    if hp and hostrc is None:
        hostrc = hp.poll()
        if hostrc is not None: open(out + "/host-done", "w").write("x")
    time.sleep(.3)
progress()
done = os.path.exists(out + "/done.log")
if hp and hostrc is None and done:  # the host may finish a moment after the script (as run_hosted.py)
    try: hostrc = hp.wait(30)
    except subprocess.TimeoutExpired: pass
if tboot: print(f"boot took {tboot - t0:.1f} s; the script ran {time.time() - tboot:.1f} s", flush=True)
time.sleep(1)
subprocess.run(["pkill", "-KILL", "-s", str(p.pid)])
if hp and hp.poll() is None: hp.kill()
shutil.copytree(out, work + "/out")
# Invalid: Amiberry fell back to pcap, or a host command was to reach AROS and the tap was
# never opened through the TAP backend. A script that never starts the network needs neither.
log = open(work + "/amiberry.log", "rb").read()
if b"BPF filter" in log or (host and b"via TAP backend" not in log):
    print("BENCH INVALID: Amiberry did not open aros0 through its TAP backend (pcap fallback); "
          "the host could not reach AROS")
    sys.exit(3)
# What the system wrote stays for a look: WORKDIR/upper over the image named in
# WORKDIR/layers.txt (or WORKDIR/AROS itself after a copy fallback).
guest_overlay.release(os.path.abspath(work), sysd, gmode, keep=bool(halted or stalled))
if halted:
    print("AROS CRASHED:", halted)
    sys.exit(4)
if stalled:
    print("STALLED:", stalled)
    sys.exit(5)
shutil.rmtree(home, ignore_errors=True)
print("AROS script", "finished" if done else "DID NOT FINISH", f"after {time.time() - t0:.0f} s; host rc {hostrc}")
if host and hostrc == 3:
    print("BENCH INVALID: the host command reported no contact with AROS (host.log)")
    sys.exit(3)
if host and hp is None:
    print("BENCH INVALID: the host command never started (no trigger file)")
    sys.exit(3)
sys.exit(0 if done and (not host or hostrc == 0) else 1)
