#!/usr/bin/env python3
"""auth_endpoint_check.py ERA_CLIENT_TLS POSIX_SERVER_TLS - ADR 015 on the host: Bearer over TLS.

Our TLS server with TOKEN_FILE, our client (one call kept across runs, ERA_TOKEN_FILE) and raw TLS
requests:
- the right token in each era (auto, modern, legacy): answered;
- a wrong token, none: rc AUTH (13) with HTTP 401 at the first step, no era fallback, nothing
  carried out (the server's done and era counters do not move; its auth_refused does);
- raw requests: 401 with WWW-Authenticate before the path or method is looked at; a token in the
  URL is not a credential; a duplicate header is 400;
- rotation: the server restarted with a new token refuses the old one and takes the new;
- start-up: a token over plaintext refused without PLAIN_AUTH, taken with it (lab); a malformed
  token refused at start;
- hygiene: the token appears in no output of either side.
PASS/FAIL lines, then "N failures"."""
import os, re, socket, ssl, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tls_stub import make_set

client, server = sys.argv[1], sys.argv[2]
plain_server = sys.argv[3] if len(sys.argv) > 3 else server.replace("_tls", "")
fails = 0
LIVE = []


def check(name, ok, info=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + (f"  [{str(info)[:400]}]" if info and not ok else ""), flush=True)
    fails += not ok


tmp = tempfile.mkdtemp()
good = make_set(tmp, ["localhost", "127.0.0.1"])["good"]
CA = f"{tmp}/ca.crt"
TOKEN = "t0k-" + os.urandom(12).hex()          # 28 characters, fresh each run
TOKEN2 = "t0k-" + os.urandom(12).hex()
WRONG = "wrong-" + os.urandom(8).hex()


def tokfile(name, value):
    p = f"{tmp}/{name}"
    with open(p, "w") as f:
        f.write(value + "\n")
    os.chmod(p, 0o600)
    return p


TF, TF2, WF = tokfile("token", TOKEN), tokfile("token2", TOKEN2), tokfile("wrong", WRONG)
outputs = []


def start(port, token_file, tls=True, extra=None):
    env = dict(os.environ, TOKEN_FILE=token_file)
    if tls:
        env.update(TLS_CERT=good[0], TLS_KEY=good[1])
    env.update(extra or {})
    p = subprocess.Popen([server if tls else plain_server, str(port), "60000"], env=env, stdout=subprocess.DEVNULL,
                         stderr=subprocess.PIPE, text=True)
    LIVE.append(p)
    for _ in range(100):
        if p.poll() is not None:
            return p
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            return p
        except OSError:
            time.sleep(0.05)
    return p


def stop(p):
    p.terminate()
    try:
        _, err = p.communicate(timeout=10)
    except subprocess.TimeoutExpired:
        p.kill()
        _, err = p.communicate()
    outputs.append(err)
    m = re.search(r"done=(\d+).*modern=(\d+) legacy=(\d+) version=(\d+) auth_refused=(\d+)", err)
    return dict(zip(("done", "modern", "legacy", "version", "auth_refused"), map(int, m.groups()))) if m else {}, err


def run(port, mode, token_file, *steps):
    env = dict(os.environ, ERA_TLSCA=CA, ERA_TLSNAME="localhost")
    if token_file:
        env["ERA_TOKEN_FILE"] = token_file
    p = subprocess.run([client, str(port), mode, "15000", "0", *steps], capture_output=True, text=True, timeout=120, env=env)
    outputs.append(p.stdout + p.stderr)
    rows = [dict(kv.split("=", 1) for kv in l.split(" answer=")[0].split(" ")) | {"answer": l.split(" answer=", 1)[1]}
            for l in p.stdout.splitlines() if l.startswith("step=")]
    return rows, p.stdout[-300:] + p.stderr[-300:]


def raw(port, head):
    ctx = ssl.create_default_context(cafile=CA)
    with socket.create_connection(("127.0.0.1", port), 5) as s, ctx.wrap_socket(s, server_hostname="localhost") as t:
        t.sendall(head.encode())
        b = b""
        while True:
            k = t.recv(4096)
            if not k:
                break
            b += k
    return b.decode(errors="replace")


BODY = ('{"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",'
        '"io.modelcontextprotocol/clientCapabilities":{},"io.modelcontextprotocol/clientInfo":{"name":"auth_check","version":"1"}}}}')


def post(port, auth=None, target="/mcp", proto="2026-07-28"):
    h = f"POST {target} HTTP/1.1\r\nHost: localhost:{port}\r\nContent-Type: application/json\r\n" \
        f"Accept: application/json, text/event-stream\r\nMCP-Protocol-Version: {proto}\r\nMcp-Method: tools/list\r\n"
    if auth:
        h += f"Authorization: {auth}\r\n"
    return raw(port, h + f"Content-Length: {len(BODY)}\r\n\r\n" + BODY)


port = 19400
AUTH = "13"


def right_runs(tag):
    for mode in ("auto", "modern", "legacy"):
        rows, out = run(port, mode, TF, "call:echo:{\"n\":4}", "list")
        era = "2" if mode == "legacy" else "1"
        check(f"{tag}right token, {mode}: answered, era {'legacy' if era == '2' else 'modern'}",
              len(rows) == 2 and all(r["rc"] == "0" and r["era"] == era for r in rows) and '"n":4' in rows[0]["answer"], rows or out)
    r = post(port, "Bearer " + TOKEN)
    check(f"{tag}raw, the right Bearer: 200", r.startswith("HTTP/1.1 200"), r[:120])


# A: only what is authorised, for the reference counts
srv = start(port, TF)
check("server: TLS with a token starts", srv.poll() is None)
right_runs("[A] ")
ref, _ = stop(srv)
# B: the same, plus every refusal
srv = start(port, TF)
right_runs("[B] ")
for label, tf in (("wrong token", WF), ("no token", None)):
    for mode in ("auto", "modern", "legacy"):
        rows, out = run(port, mode, tf, "call:echo:{\"n\":5}", "call:echo:{\"n\":6}")
        want = "1" if mode == "modern" else "0"        # modern is configured; auto and legacy learn nothing
        check(f"{label}, {mode}: every run ends AUTH with HTTP 401, no era learnt, no fallback, nothing answered",
              len(rows) == 2 and all(r["rc"] == AUTH and r["status"] == "401" and r["era"] == want and r.get("fallbacks", "0") == "0"
                                     and '"n"' not in r["answer"] for r in rows), rows or out)
r = post(port)
check("raw, no Authorization: 401 with WWW-Authenticate: Bearer", r.startswith("HTTP/1.1 401") and 'WWW-Authenticate: Bearer realm="mcp"' in r, r[:200])
r = post(port, target=f"/mcp?access_token={TOKEN}")
check("raw, the token in the URL's query: not a credential (401)", r.startswith("HTTP/1.1 401"), r[:120])
r = post(port, "Basic " + TOKEN)
check("raw, another scheme: 401", r.startswith("HTTP/1.1 401"), r[:120])
r = post(port, target="/elsewhere")
check("raw, another path without a token: 401, not 404 (nothing learnt)", r.startswith("HTTP/1.1 401"), r[:120])
r = raw(port, f"GET /mcp HTTP/1.1\r\nHost: localhost:{port}\r\n\r\n")
check("raw, GET without a token: 401, not 405", r.startswith("HTTP/1.1 401"), r[:120])
r = raw(port, f"POST /mcp HTTP/1.1\r\nHost: localhost:{port}\r\nAuthorization: Bearer {TOKEN}\r\nAuthorization: Bearer {TOKEN}\r\n"
              f"Content-Type: application/json\r\nContent-Length: 2\r\n\r\n{{}}")
check("raw, Authorization twice: 400", r.startswith("HTTP/1.1 400"), r[:120])
c, err = stop(srv)
check("server: the refusals reached no tool and no era counter (done, modern, legacy as without them)",
      c and ref and all(c[k] == ref[k] for k in ("done", "modern", "legacy", "version")), (ref, c, err[-200:]))
check("server: auth_refused counts every 401 (12 runs refused at their first request, 5 raw)",
      c and ref and ref["auth_refused"] == 0 and c["auth_refused"] == 12 + 5, (ref, c))

# rotation: the same port, a new token
srv = start(port, TF2)
rows, out = run(port, "auto", TF, "list")
check("rotation: the old token refused (AUTH, 401)", rows and rows[0]["rc"] == AUTH and rows[0]["status"] == "401", rows or out)
rows, out = run(port, "auto", TF2, "list")
check("rotation: the new token answered", rows and rows[0]["rc"] == "0", rows or out)
stop(srv)

# start-up rules
port += 1
p = start(port, TF, tls=False)
time.sleep(0.3)
_, err = stop(p) if p.poll() is None else (None, p.communicate()[1])
outputs.append(err or "")
check("plaintext with a token: refused at start", "refused over plaintext" in (err or ""), err)
p = start(port, TF, tls=False, extra={"PLAIN_AUTH": "1"})
ok = p.poll() is None
if ok:
    s = socket.create_connection(("127.0.0.1", port), 5)
    s.sendall((f"POST /mcp HTTP/1.1\r\nHost: localhost:{port}\r\nContent-Type: application/json\r\nMCP-Protocol-Version: 2026-07-28\r\n"
               f"Mcp-Method: tools/list\r\nAuthorization: Bearer {TOKEN}\r\nContent-Length: {len(BODY)}\r\n\r\n{BODY}").encode())
    a = s.recv(4096).decode(errors="replace")
    s.close()
    ok = a.startswith("HTTP/1.1 200")
    stop(p)
check("plaintext with a token and PLAIN_AUTH (lab): starts and answers the right token", ok)
p = start(port + 1, tokfile("short", "too-short"))
time.sleep(0.3)
_, err = stop(p) if p.poll() is None else (None, p.communicate()[1])
outputs.append(err or "")
check("a malformed token (too short): refused at start", "invalid token" in (err or ""), err)

leaks = [o for o in outputs if any(t in o for t in (TOKEN, TOKEN2, WRONG))]
check("no output of the server or the client contains a token", not leaks, leaks[:1])
for p in LIVE:
    if p.poll() is None:
        p.kill()
print(f"{fails} failures")
sys.exit(fails != 0)
