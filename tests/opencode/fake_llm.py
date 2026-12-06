#!/usr/bin/env python3
"""OpenCode pilot, step 2: a deterministic OpenAI-compatible chat endpoint, so the engine issues a
tool call without a real model. Test-only. Importable (FakeLLM) by pilot_check.py, or run alone:

    fake_llm.py PORT LOG [CODE]

On a request whose last message is not a tool result it answers with one call of `execute` (the
engine offers MCP tools through Code Mode) whose script is the current `code`; when the request
carries a tool result it answers "RESULT: " and that result. Each request is kept (tools offered,
roles, the system text) for the checks. Streams (SSE) when asked.
"""
import json
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def content_text(c):
    if isinstance(c, str):
        return c
    if isinstance(c, list):
        return "".join(p.get("text", "") for p in c if isinstance(p, dict))
    return ""


class FakeLLM:
    def __init__(self, port, log=None):
        self.code = ""
        self.requests = []
        self.lock = threading.Lock()
        self.log = log
        llm = self

        class H(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def reply(self, body, ctype="application/json"):
                self.send_response(200)
                self.send_header("content-type", ctype)
                self.send_header("content-length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                self.reply(json.dumps({"object": "list", "data": [{"id": "m", "object": "model"}]}).encode())

            def do_POST(self):
                n = int(self.headers.get("content-length") or 0)
                req = json.loads(self.rfile.read(n) or b"{}")
                msgs = req.get("messages") or []
                tools = [t.get("function", {}).get("name") for t in req.get("tools") or []]
                last = msgs[-1] if msgs else {}
                rec = {"t": time.time(), "tools": tools, "roles": [m.get("role") for m in msgs],
                       "system": "".join(content_text(m.get("content")) for m in msgs if m.get("role") == "system"),
                       "last": content_text(last.get("content"))[:2000]}
                with llm.lock:
                    llm.requests.append(rec)
                    if llm.log:
                        with open(llm.log, "a") as f:
                            f.write(json.dumps({k: v for k, v in rec.items() if k != "system"}) + "\n")
                if last.get("role") == "tool":
                    delta, finish = {"role": "assistant", "content": "RESULT: " + content_text(last.get("content"))}, "stop"
                elif "execute" in tools and llm.code:
                    delta = {"role": "assistant", "content": None, "tool_calls": [{
                        "index": 0, "id": f"call_{len(llm.requests)}", "type": "function",
                        "function": {"name": "execute", "arguments": json.dumps({"code": llm.code})}}]}
                    finish = "tool_calls"
                else:
                    delta, finish = {"role": "assistant", "content": "NO TOOL"}, "stop"
                usage = {"prompt_tokens": 10, "completion_tokens": 5, "total_tokens": 15}
                if req.get("stream"):
                    self.send_response(200)
                    self.send_header("content-type", "text/event-stream")
                    self.send_header("cache-control", "no-cache")
                    self.end_headers()
                    for chunk in ({"choices": [{"index": 0, "delta": delta, "finish_reason": None}]},
                                  {"choices": [{"index": 0, "delta": {}, "finish_reason": finish}], "usage": usage}):
                        chunk.update({"id": "chatcmpl-pilot", "object": "chat.completion.chunk", "created": int(time.time()), "model": "m"})
                        self.wfile.write(b"data: " + json.dumps(chunk).encode() + b"\n\n")
                    self.wfile.write(b"data: [DONE]\n\n")
                    self.wfile.flush()
                    return
                msg = dict(delta)
                for c in msg.get("tool_calls") or []:
                    c.pop("index", None)
                self.reply(json.dumps({"id": "chatcmpl-pilot", "object": "chat.completion", "created": int(time.time()),
                                       "model": "m", "choices": [{"index": 0, "message": msg, "finish_reason": finish}],
                                       "usage": usage}).encode())

        self.server = ThreadingHTTPServer(("127.0.0.1", port), H)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    def start(self):
        self.thread.start()
        return self

    def stop(self):
        self.server.shutdown()


if __name__ == "__main__":
    f = FakeLLM(int(sys.argv[1]), sys.argv[2])
    f.code = sys.argv[3] if len(sys.argv) > 3 else 'return await tools.arostest.fixed_volumes({ tag: "pilot" })'
    f.start()
    f.thread.join()
