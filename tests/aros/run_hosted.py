#!/usr/bin/env python3
"""Boots a hosted AROS image in a private network and mount namespace (no
privileges, no change to the host's network) with a tap link, runs an
AmigaDOS script and a host command beside it. The guest is an overlay of the
image (guest_overlay.py): the image is never copied or written; what the run
writes stays in WORKDIR/upper.

usage: run_hosted.py WORKDIR SCRIPT BIN_DIR [--timeout S] [--trigger FILE -- HOST COMMAND...]
The image comes from $AROS_IMAGE (.../linux-x86_64/AROS). AROS is 192.168.166.2,
the host .1. Files the script writes to SYS:out/ end in WORKDIR/out. The host
command starts when SYS:out/FILE appears; it may create $AROS_OUT/<name>.
AROS_HOST_TAP=1: no private namespace; the persistent tap of tools/host-tap.sh in the host's own
namespace, so that the host's services (Avahi) see AROS (ISSUE-0013 acceptance), as run_amiga.py."""
import os, sys, shutil, subprocess, time, signal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import guest_overlay

hosttap = os.environ.get("AROS_HOST_TAP") == "1"
if not hosttap and os.environ.get("AROS_NS") != "1":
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
timeout, trigger = float(opt("--timeout", 90)), opt("--trigger", "go")
work, script, bins = argv
# A host command runs only after one valid MCP transaction with AROS (tests/aros/gate.py):
# without it, a run where the host never reached AROS could pass on silence. --no-gate only
# for a peer that must start before any server answers, and it must then fail on silence itself.
if host and not nogate:
    host = [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "gate.py"), gate, "--"] + host
img = os.environ["AROS_IMAGE"]
if hosttap:
    if subprocess.run(["ip", "link", "show", "aros0"], capture_output=True).returncode:
        sys.exit("AROS_HOST_TAP=1 needs the persistent tap: tools/host-tap.sh up")
for c in () if hosttap else (["ip", "tuntap", "add", "dev", "aros0", "mode", "tap"], ["ip", "addr", "add", "192.168.166.1/24", "dev", "aros0"],
          ["ip", "link", "set", "aros0", "up"], ["ip", "link", "set", "lo", "up"],
          ["ip", "route", "add", "224.0.0.0/4", "dev", "aros0"]):
    subprocess.run(c, check=True)

shutil.rmtree(work, ignore_errors=True)
os.makedirs(work)
sysd, gmode = guest_overlay.compose(img, os.path.abspath(work))
out = sysd + "/out"; os.makedirs(out)
for f in os.listdir(bins):
    if os.path.isfile(os.path.join(bins, f)): shutil.copy2(os.path.join(bins, f), sysd + "/C/" + f)
with open(sysd + "/System/Network/AROSTCP/db/interfaces", "a") as f:
    f.write("\neth0 DEV=DEVS:Networks/tap.device UNIT=0 IP=192.168.166.2 NETMASK=255.255.255.0 UP\n")
body = open(script, "rb").read()
open(sysd + "/S/mcp-run", "wb").write(b"FailAt 21\n" + body + b"\nEcho >SYS:out/done.log done\nShutdown\n")
open(sysd + "/S/User-Startup", "w").write("Run >NIL: Execute S:mcp-run\n")
log = open(work + "/serial.log", "wb")
p = subprocess.Popen(["xvfb-run", "-a", "boot/linux/AROSBootstrap"], cwd=sysd, stdout=log, stderr=log,
                     stdin=subprocess.DEVNULL, start_new_session=True)
t0, hostrc, hp = time.time(), None, None

def stop_all(signum, frame):
    """SIGTERM or SIGINT: AROS's session and the host command go too (as run_amiga.py; a killed
    runner once left AROS, the engine and the host checker running)."""
    try: os.killpg(p.pid, signal.SIGKILL)
    except ProcessLookupError: pass
    if hp and hp.poll() is None:
        hp.send_signal(signal.SIGTERM)
        try: hp.wait(15)
        except subprocess.TimeoutExpired: hp.kill()
    sys.exit(128 + signum)
signal.signal(signal.SIGTERM, stop_all)
signal.signal(signal.SIGINT, stop_all)
while time.time() - t0 < timeout and p.poll() is None and not os.path.exists(out + "/done.log"):
    if host and hp is None and os.path.exists(f"{out}/{trigger}"):
        hp = subprocess.Popen(host, env={**os.environ, "AROS_OUT": out}, stdout=open(work + "/host.log", "wb"), stderr=subprocess.STDOUT)
    if hp and hostrc is None:
        hostrc = hp.poll()
        if hostrc is not None: open(out + "/host-done", "w").write("x")
    time.sleep(.2)
done = os.path.exists(out + "/done.log")
if hp and hostrc is None:           # the script may end on host-done before the loop saw the exit
    try: hostrc = hp.wait(30)
    except subprocess.TimeoutExpired: pass
time.sleep(1)
try: os.killpg(p.pid, signal.SIGTERM); time.sleep(.5); os.killpg(p.pid, signal.SIGKILL)
except ProcessLookupError: pass
if hp and hp.poll() is None: hp.kill()
shutil.copytree(out, work + "/out")
guest_overlay.release(os.path.abspath(work), sysd, gmode)
print("AROS script", "finished" if done else "DID NOT FINISH", f"after {time.time() - t0:.0f} s; host rc {hostrc}")
if host and hostrc == 3:
    print("BENCH INVALID: the host command reported no contact with AROS (host.log)")
    sys.exit(3)
if host and hp is None:
    print("BENCH INVALID: the host command never started (no trigger file)")
    sys.exit(3)
sys.exit(0 if done and (not host or hostrc == 0) else 1)
