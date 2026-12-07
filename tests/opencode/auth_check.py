#!/usr/bin/env python3
"""Authentication evidence against the pinned engine v2.4.5 (host only). Run by run_bridge.sh:

    CHECK=auth_check.py AUTH_PROBE_TOKEN=... sh tests/opencode/run_bridge.sh OPENCODE build/oc4a/out/ocabridge build/posix_server WORK

1. Direct mode (ADR 015): the engine's remote MCP client with `headers` and `oauth: false`, against an
   endpoint that requires `Authorization: Bearer`. A recording proxy (BearerFront, 127.0.0.1:18790)
   sits in front of posix_server (18765): which requests carry the header (the era probe,
   initialize, tools/list, tools/call, GET, DELETE), in each protocol setting; whether `{env:NAME}`
   is substituted; what a wrong token and a 401 lead to, with and without oauth (any OAuth discovery
   request).
2. The bridge's link to the engine: what the engine accepts besides Basic. `auth_token` in the query,
   the client-MCP single-use ticket (TTL, reuse, binding to the name), the pairing code and its
   session token, a Bearer password.

PASS/FAIL lines for what is asserted, OBS lines for what is only recorded.
"""
import asyncio
import re
import base64
import http.client
import http.server
import json
import os
import socketserver
import sys
import threading
import time
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bridge_check as bc  # noqa: E402
from fake_llm import FakeLLM  # noqa: E402

BASE, PW, DIR = sys.argv[1:4]
TOKEN = os.environ.get("AUTH_PROBE_TOKEN", "")
LOC = "location%5Bdirectory%5D=" + urllib.parse.quote(DIR, safe="")
FRONT = 18790
check, obs = bc.check, bc.obs


class BearerFront:
    """A proxy that refuses any request without `Authorization: Bearer <want>` (401) and records
    every request: HTTP method, path, the JSON-RPC methods in its body, the header's state."""

    def __init__(self, port, upstream, want):
        self.log, self.want, me = [], want, self

        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def handle_one(self):
                n = int(self.headers.get("content-length") or 0)
                body = self.rfile.read(n) if n else b""
                try:
                    j = json.loads(body) if body else None
                    rpc = [m.get("method", "(response)") for m in (j if isinstance(j, list) else [j])] if j else []
                except ValueError:
                    rpc = ["(not json)"]
                a = self.headers.get("authorization")
                state = "missing" if not a else ("ok" if a == "Bearer " + me.want else "wrong:" + a[:40])
                me.log.append({"t": time.monotonic(), "http": self.command, "path": self.path, "rpc": rpc, "auth": state,
                               "version": self.headers.get("mcp-protocol-version")})
                if state != "ok":
                    self.send_response(401)
                    self.send_header("WWW-Authenticate", 'Bearer realm="aros-mcp"')
                    self.send_header("content-length", "0")
                    self.send_header("connection", "close")
                    self.end_headers()
                    self.close_connection = True
                    return
                c = http.client.HTTPConnection("127.0.0.1", upstream, timeout=120)
                hd = {k: v for k, v in self.headers.items() if k.lower() not in ("authorization", "host", "connection")}
                c.request(self.command, self.path, body=body or None, headers=hd)
                r = c.getresponse()
                self.send_response(r.status)
                for k, v in r.getheaders():
                    if k.lower() not in ("transfer-encoding", "connection", "content-length"):
                        self.send_header(k, v)
                self.send_header("connection", "close")
                self.end_headers()
                while True:
                    chunk = r.read1(65536)
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    self.wfile.flush()
                self.close_connection = True
                c.close()

            do_GET = do_POST = do_DELETE = handle_one

        class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
            daemon_threads = True
            allow_reuse_address = True

        self.srv = S(("127.0.0.1", port), H)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


async def status(name):
    st, b = await bc.aapi("GET", f"/api/mcp?{LOC}")
    for s in (b or {}).get("data") or []:
        if s.get("name") == name:
            return s
    return {}


def st(s):
    return (s.get("status") or {}).get("status")


async def wait_status(name, want, timeout=30):
    end, s = time.monotonic() + timeout, {}
    while time.monotonic() < end:
        s = await status(name)
        if (s.get("status") or {}).get("status") in want:
            return s
        await asyncio.sleep(0.3)
    return s


async def add(name, cfg):
    return await bc.aapi("PUT", f"/api/experimental/mcp/{name}?{LOC}", {"config": cfg})


async def remove(name):
    return await bc.aapi("DELETE", f"/api/experimental/mcp/{name}?{LOC}")


def summary(log):
    return ", ".join(f"{e['http']} {'+'.join(e['rpc']) or '-'} [{e['auth']}]" for e in log)[:900]


async def one_direct(llm, port, name, proto, header, oauth=False, call=True):
    """One server added at runtime behind its own BearerFront; returns (status, log)."""
    f = BearerFront(port, 18765, TOKEN)
    cfg = {"type": "remote", "url": f"http://127.0.0.1:{port}/mcp", "protocol": proto, "timeout": {"startup": 12000}}
    if oauth is False:
        cfg["oauth"] = False
    if header is not None:
        cfg["headers"] = {"Authorization": header}
    await add(name, cfg)
    s = await wait_status(name, ("connected", "failed", "needs_auth", "needs_client_registration"), 25)
    ft = None
    if st(s) == "connected" and call:
        sid, items, reqs = await bc.run_call(llm, f"return await tools.{name}.list_volumes({{}})")
        ft = bc.final_text(items or [])
    await remove(name)
    await asyncio.sleep(1.0)
    f.stop()
    return s, f.log, ft


async def direct(llm):
    port = FRONT
    for proto in ("auto", "legacy", "2026-07-28"):
        port += 1
        name = "authok" + proto.replace("-", "")[:6]
        tag = f"[direct {proto}, literal Bearer, oauth false]"
        s, log, ft = await one_direct(llm, port, name, proto, "Bearer " + TOKEN)
        check(f"{tag} connected", st(s) == "connected", json.dumps(s)[:300])
        check(f"{tag} a tool call answered through the Bearer-protected endpoint", bool(ft) and ("Work" in ft or "volume" in ft.lower()), (ft or "")[:160])
        obs(f"{tag} requests", summary(log))
        check(f"{tag} every request carried the right Bearer", bool(log) and all(e["auth"] == "ok" for e in log),
              summary([e for e in log if e["auth"] != "ok"]))
        obs(f"{tag} JSON-RPC methods carried", ", ".join(sorted({m for e in log for m in e["rpc"]})))
        obs(f"{tag} HTTP methods", ", ".join(sorted({e['http'] for e in log})))

    # {env:NAME} in opencode.json (run_bridge.sh writes OC_MCP_JSON as its "mcp" key): port 18799
    f = BearerFront(18799, 18765, TOKEN)
    r = await bc.aapi("POST", f"/api/experimental/mcp/envstatic/connect?{LOC}")
    obs("[direct {env:NAME} in opencode.json] reconnect", r[0])
    s = await wait_status("envstatic", ("connected", "failed", "needs_auth", "needs_client_registration"), 25)
    await asyncio.sleep(0.5)
    obs("[direct {env:NAME} in opencode.json] status", json.dumps(s)[:200])
    obs("[direct {env:NAME} in opencode.json] what arrived", summary(f.log)[:300])
    if os.environ.get("OC_MCP_JSON"):
        check("[direct {env:NAME} in opencode.json] substituted from the engine's environment: connected, the right Bearer",
              st(s) == "connected" and bool(f.log) and all(e["auth"] == "ok" for e in f.log), summary(f.log)[:200])
    f.stop()

    port += 1
    s, log, ft = await one_direct(llm, port, "authenv", "auto", "Bearer {env:AUTH_PROBE_TOKEN}", call=False)
    obs("[direct {env:NAME} in a header, added at runtime] status", json.dumps(s)[:200])
    obs("[direct {env:NAME} in a header, added at runtime] what arrived", summary(log)[:200])

    for label, header, oauth in (("wrong token, oauth false", "Bearer nope", False),
                                 ("wrong token, oauth default", "Bearer nope", None),
                                 ("no header, oauth default", None, None)):
        port += 1
        s, log, ft = await one_direct(llm, port, "authbad", "auto", header, oauth=oauth, call=False)
        check(f"[direct {label}] refused by the endpoint, not connected", st(s) != "connected", json.dumps(s)[:300])
        obs(f"[direct {label}] engine status", json.dumps(s)[:300])
        obs(f"[direct {label}] requests", summary(log))
        obs(f"[direct {label}] OAuth discovery requests", ", ".join(e["path"] for e in log if e["path"].startswith("/.well-known")) or "none")


async def native(llm):
    """The engine against our own endpoint: posix_server_tls with TOKEN_FILE (ADR 015 implemented),
    https, its certificate trusted through NODE_EXTRA_CA_CERTS given to the engine at start
    (AUTH_CERTS: a directory from tls_stub.make_set, made before the engine)."""
    import subprocess
    d = os.environ.get("AUTH_CERTS")
    srv_bin = os.environ.get("POSIX_SERVER_TLS")
    if not d or not srv_bin:
        check("[native] AUTH_CERTS and POSIX_SERVER_TLS given", False)
        return
    tf = os.path.join(d, "token")
    with open(tf, "w") as f:
        f.write(TOKEN + "\n")
    port = 18795
    env = dict(os.environ, TOKEN_FILE=tf, TLS_CERT=os.path.join(d, "good.crt"), TLS_KEY=os.path.join(d, "good.key"))
    srv = subprocess.Popen([srv_bin, str(port), "60000"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    await asyncio.sleep(0.5)
    url = f"https://localhost:{port}/mcp"
    for proto in ("auto", "legacy", "2026-07-28"):
        name = "native" + proto.replace("-", "")[:6]
        tag = f"[native {proto}, Bearer over TLS]"
        await add(name, {"type": "remote", "url": url, "oauth": False, "protocol": proto,
                         "headers": {"Authorization": "Bearer " + TOKEN}, "timeout": {"startup": 15000}})
        s = await wait_status(name, ("connected", "failed", "needs_auth", "needs_client_registration"), 25)
        check(f"{tag} connected to our endpoint", st(s) == "connected", json.dumps(s)[:300])
        if st(s) == "connected":
            sid, items, reqs = await bc.run_call(llm, f"return await tools.{name}.list_volumes({{}})")
            ft = bc.final_text(items or [])
            check(f"{tag} list_volumes answered", "Work" in ft, ft[:160])
        await remove(name)
        await asyncio.sleep(0.5)
    for label, hdr in (("wrong token", "Bearer wrong-" + "0" * 20), ("no token", None)):
        cfg = {"type": "remote", "url": url, "oauth": False, "protocol": "auto", "timeout": {"startup": 10000}}
        if hdr:
            cfg["headers"] = {"Authorization": hdr}
        await add("nativebad", cfg)
        s = await wait_status("nativebad", ("connected", "failed", "needs_auth", "needs_client_registration"), 25)
        check(f"[native {label}] refused by our endpoint: needs_auth, HTTP 401", st(s) == "needs_auth" and "401" in json.dumps(s), json.dumps(s)[:300])
        await remove("nativebad")
        await asyncio.sleep(0.5)
    srv.terminate()
    _, err = srv.communicate(timeout=10)
    m = re.search(r"done=(\d+).*auth_refused=(\d+)", err)
    obs("[native] endpoint counters", m.group(0) if m else err[-200:])
    check("[native] the endpoint counted the refusals (auth_refused > 0) and answered the rest", bool(m) and int(m.group(2)) > 0 and int(m.group(1)) > 0)
    check("[native] the token is not in the endpoint's output", TOKEN not in err)


def raw(method, path, headers=None, body=None):
    req = urllib.request.Request(BASE + path, method=method, headers=headers or {},
                                 data=None if body is None else json.dumps(body).encode())
    try:
        with urllib.request.urlopen(req, timeout=15) as r:
            t = r.read()
            return r.status, t.decode(errors="replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace")


def basic(pw):
    return {"authorization": "Basic " + base64.b64encode(f"opencode:{pw}".encode()).decode()}


async def ws_open(path, headers=None):
    import websockets
    uri = BASE.replace("http://", "ws://") + path
    try:
        async with websockets.connect(uri, additional_headers=headers or {}, open_timeout=10) as w:
            await w.close()
            return 101
    except websockets.exceptions.InvalidStatus as e:
        return e.response.status_code
    except Exception as e:  # noqa: BLE001
        return repr(e)[:80]


async def engine_auth(llm):
    check("[engine] no credential: 401", raw("GET", "/api/info")[0] == 401)
    check("[engine] Basic opencode:PASSWORD: 200", raw("GET", "/api/info", basic(PW))[0] == 200)
    q = urllib.parse.quote(base64.b64encode(f"opencode:{PW}".encode()).decode())
    st = raw("GET", f"/api/info?auth_token={q}")[0]
    check("[engine] auth_token=base64(opencode:PASSWORD) in the query: 200", st == 200, st)
    st = raw("GET", "/api/info", {"authorization": "Bearer " + PW})[0]
    obs("[engine] Authorization: Bearer PASSWORD", st)

    # the client-MCP single-use ticket
    name = "tkt"
    route = f"/api/experimental/client-mcp?name={name}&{LOC}"
    st, b = raw("POST", f"/api/experimental/client-mcp/token?name={name}&{LOC}", {**basic(PW), "x-opencode-ticket": "1"})
    obs("[ticket] mint answer", f"{st} {b[:160]}")
    check("[ticket] minted with Basic and x-opencode-ticket: 1", st == 200 and "ticket" in b, f"{st} {b[:120]}")
    st2, b2 = raw("POST", f"/api/experimental/client-mcp/token?name={name}&{LOC}", basic(PW))
    check("[ticket] minting without x-opencode-ticket refused", st2 >= 400, f"{st2} {b2[:100]}")
    st3, b3 = raw("POST", f"/api/experimental/client-mcp/token?name={name}&{LOC}", {"x-opencode-ticket": "1"})
    check("[ticket] minting without a credential refused (a ticket needs the password first)", st3 == 401, st3)
    if st == 200:
        t = json.loads(b)["data"] if "data" in json.loads(b) else json.loads(b)
        tk, ttl = t.get("ticket"), t.get("expires_in")
        obs("[ticket] expires_in", ttl)
        r1 = await ws_open(route + "&ticket=" + urllib.parse.quote(tk))
        check("[ticket] the WebSocket opened with the ticket alone, no Basic", r1 == 101, r1)
        r2 = await ws_open(route + "&ticket=" + urllib.parse.quote(tk))
        check("[ticket] the same ticket again: refused (single use)", r2 != 101, r2)
        st, b = raw("POST", f"/api/experimental/client-mcp/token?name={name}&{LOC}", {**basic(PW), "x-opencode-ticket": "1"})
        tk2 = json.loads(b).get("data", json.loads(b)).get("ticket")
        r3 = await ws_open(f"/api/experimental/client-mcp?name=other&{LOC}&ticket=" + urllib.parse.quote(tk2))
        check("[ticket] a ticket used for another name: refused (bound to the name)", r3 != 101, r3)

    # pairing: a short-lived code, redeemed for a session token "to use as the password"
    st, b = raw("POST", "/api/pair", basic(PW))
    obs("[pair] POST /api/pair", f"{st} {b[:160]}")
    code = None
    try:
        j = json.loads(b)
        code = (j.get("data") or j).get("code")
    except ValueError:
        pass
    if code:
        st, b = raw("GET", f"/auth/connect/{code}", {"accept": "application/json"})
        obs("[pair] redeem", f"{st} {b[:160]}")
        tok = None
        try:
            j = json.loads(b)
            tok = (j.get("data") or j).get("token")
        except ValueError:
            pass
        check("[pair] the code redeemed for a session token, without the password", st == 200 and bool(tok), f"{st} {b[:100]}")
        if tok:
            check("[pair] the session token works as the Basic password", raw("GET", "/api/info", basic(tok))[0] == 200)
            obs("[pair] the session token as Bearer", raw("GET", "/api/info", {"authorization": "Bearer " + tok})[0])
            r = await ws_open(route.replace("tkt", "pairws"), basic(tok))
            check("[pair] the client-MCP WebSocket opened with Basic opencode:SESSION_TOKEN", r == 101, r)
            st, b = raw("GET", f"/auth/connect/{code}", {"accept": "application/json"})
            check("[pair] the code again: refused (single use)", st >= 400 or "token" not in b, f"{st} {b[:80]}")
    else:
        check("[pair] a pairing code minted", False, b[:120])


async def main():
    llm = FakeLLM(bc.LLM_PORT).start()
    parts = sys.argv[7].split(",") if len(sys.argv) > 7 else ["direct", "engine_auth"]   # native: PARTS=native with AUTH_CERTS, POSIX_SERVER_TLS and NODE_EXTRA_CA_CERTS
    for p in parts:
        await globals()[p](llm)
    llm.stop()
    print(f"{bc.results['pass']} passed, {bc.results['fail']} failed")
    return 1 if bc.results["fail"] else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
