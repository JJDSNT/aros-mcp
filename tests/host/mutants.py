#!/usr/bin/env python3
"""Does test_core notice broken code? Each entry must make it fail."""
import subprocess, shutil, tempfile, os, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
M = [
 ("json", "if (mcp_json_str_eq_node(doc, k, doc, count)) return MCP_JSON_SYNTAX;", ""),
 ("json", "if (depth >= MCP_JSON_MAX_DEPTH) return MCP_JSON_LIMIT;", "if (depth >= 15) return MCP_JSON_LIMIT;"),
 ("json", "if (u >= 0xDC00 && u <= 0xDFFF) return 0;", ""),
 ("json", "if (c == 0xED && s[1] > 0x9F) return 0;", ""),
 ("json", "if (c < 0x20) return 0;", ""),
 ("json", "ex = ex - frac + tz;", "ex = ex - frac;"),
 ("json", "if (v > lim / 10) return range;", ""),
 ("json", "if (!w->after_key) misuse(w);", ""),
 ("schema", 'return "unsupported schema keyword";', "continue;"),
 ("schema", 'if (closed) { *key = -1; return "unexpected property"; }', ""),
 ("schema", "val < b))", "val <= b))"),
 ("schema", "val > b))", "val >= b))"),
 ("schema", "if (r == MCP_INT_NOT_INTEGRAL) return \"expected integer\";", ""),
 ("server", 'if (starts(&c, method, "notifications/")) return 202;', "return 202;"),
 ("server", "if (meta && !header_eq(c, meta->name, name))", "if (0)"),
 ("server", "if (!header_eq(&c, meta->method, method))", "if (0)"),
 ("server", "if (meta && !header_eq(&c, meta->version, ver))", "if (0)"),
 ("server", "if (!is(&c, caps, MCP_J_OBJ))", "if (0)"),
 ("server", "if (inner.err || inner.depth || !inner.done)", "if (0)"),
 ("server", "if (q[k] < 0 || pad) return 0;", ""),
 ("server", "cache_hints(&w);\n    return result_end(c, &w);\n}\n\nstatic int do_list", "return result_end(c, &w);\n}\n\nstatic int do_list"),
 ("pool", "r->refs++;                  /* the queue's, handed to the worker */", ""),
 ("pool", "won = r->state == MCP_R_RUNNING;", "won = 1;"),
 ("pool", "won = r->state == MCP_R_CREATED || r->state == MCP_R_QUEUED || r->state == MCP_R_RUNNING;", "won = r->state != MCP_R_FREE;"),
 ("pool", "unref(q);\n        dropped = 1;", "dropped = 1;"),
 ("pool", "if (p->head < 0) p->tail = -1;", ""),
 ("pool", "ok = r->state == MCP_R_CREATED;", "ok = 1;"),
 ("pool", "i < p->count && !p->stopping", "i < p->count"),
 ("pool", "if (q->state == MCP_R_QUEUED) {", "if (1) {"),
 ("pool", "r->outcome = MCP_O_SHUTDOWN;\n            r->cancel = 1;", "r->outcome = MCP_O_SHUTDOWN;\n            r->cancel = 0;"),
 ("http", "scheme.n = 7;", "scheme.n = 7; return in_list(o, hosts) || o.n > 0;"),
 ("server", "if (!t->exposed) continue;", ""),
 ("server", "if (!t || !t->exposed)", "if (!t)"),
 ("http", "if (slot->p) return 400;", ""),
 ("http", "if (!in_list(q->host, cfg->hosts)) return 403;", ""),
 ("http", "if (q->origin.p && !own_origin", "if (0 && !own_origin"),
 ("http", "if (te.p) return clen.p ? 400 : 501;", ""),
 ("http", "if (q->content_length > cfg->max_body) return 413;", ""),
 ("http", "if (i == 0 || b[i - 1] != '\\r') return -1;", ""),
]
def run(item):
    n, (f, a, b) = item
    t = tempfile.mkdtemp()
    try:
        shutil.copytree(os.path.join(ROOT, "src"), t + "/src")
        shutil.copytree(os.path.join(ROOT, "tests"), t + "/tests")
        p = f"{t}/src/core/mcp_{f}.c"
        s = open(p).read()
        if a not in s: return "STALE", f, a
        open(p, "w").write(s.replace(a, b, 1))
        src = [f"{t}/src/core/mcp_{x}.c" for x in ("json", "schema", "server", "http", "pool")]
        test = "pool" if f == "pool" else "core"
        subprocess.run(["cc", "-std=gnu99", "-w", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-o", t + "/t", f"{t}/tests/host/test_{test}.c", *src, "-lpthread"], check=True)
        try: rc = subprocess.run([t + "/t"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=40).returncode
        except subprocess.TimeoutExpired: rc = "timeout"
        return ("SURVIVED" if rc == 0 else "killed"), f, a
    finally: shutil.rmtree(t)

from concurrent.futures import ThreadPoolExecutor
res = list(ThreadPoolExecutor(os.cpu_count()).map(run, enumerate(M)))
bad = [r for r in res if r[0] != "killed"]
for r in bad: print(*r)
print(len(M), "mutants,", len(bad), "survived or stale")
sys.exit(bool(bad))
