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
 ("server", "cache_hints(&w);\n    return result_end(c, &w);\n}\n\nstatic void list_tool", "return result_end(c, &w);\n}\n\nstatic void list_tool"),
 ("pool", "r->refs++;                  /* the queue's, handed to the worker */", ""),
 ("pool", "won = r->state == MCP_R_RUNNING;", "won = 1;"),
 ("pool", "won = live(r);", "won = r->state != MCP_R_FREE;"),
 ("pool", "won = live(r);", "won = live(r) && r->state != MCP_R_WAITING;"),
 ("pool", "unref(q);\n        dropped = 1;", "dropped = 1;"),
 ("pool", "if (p->head < 0) p->tail = -1;", ""),
 ("pool", "ok = r->state == MCP_R_CREATED;", "ok = 1;"),
 ("pool", "i < p->count && !p->stopping", "i < p->count"),
 ("pool", "if (q->state == MCP_R_QUEUED) {", "if (1) {"),
 ("pool", "    r->cancel = 1;\n    r->state = MCP_R_TERMINAL;", "    r->state = MCP_R_TERMINAL;"),
 ("pool", "if (was == MCP_R_WAITING) unref(r);", "(void)was;"),
 ("pool", "if (r->call && was != MCP_R_RUNNING) r->pool->detach(r);", ""),
 ("pool", "if (r->call && was != MCP_R_RUNNING) r->pool->detach(r);", "if (r->call) r->pool->detach(r);"),
 ("pool", "else if (r->effect != MCP_E_DONE) r->effect", "else r->effect"),
 ("pool", "r->call ? MCP_E_DONE : MCP_E_UNKNOWN", "MCP_E_UNKNOWN"),
 ("pool", "r->outcome = MCP_O_DONE;\n        r->effect = MCP_E_DONE;", "r->outcome = MCP_O_DONE;"),
 ("pool", "if (live(&p->reqs[i])) mcp_req_end", "if (live(&p->reqs[i]) && p->reqs[i].state != MCP_R_WAITING) mcp_req_end"),
 ("pool", "r->cancel = r->effect = 0;", "r->cancel = 0;"),
 ("prov", "unlink_call(s, c);\n        clear(c);", "clear(c);"),
 ("prov", "if (s->tail == i) s->tail = prev;", ""),
 ("prov", "r->effect = MCP_E_NONE;", "r->effect = MCP_E_UNKNOWN;"),
 ("prov", "r->effect = MCP_E_UNKNOWN;", "r->effect = MCP_E_NONE;"),
 ("prov", "c->state = MCP_K_DETACHED;\n        c->req = NULL;", "clear(c);"),
 ("prov", "s->quarantined++;", ""),
 ("prov", "if (r->outcome == MCP_O_TIMEOUT) s->timeouts++;", ""),
 ("prov", "health(s);\n        r->effect", "r->effect"),
 ("prov", "else if (s->quarantined == 0) s->refusing = 0;", ""),
 ("prov", "else if (s->quarantined == 0) s->refusing = 0;", "else s->refusing = 0;"),
 ("prov", "s->state == MCP_P_OPEN && !s->refusing; i++", "s->state == MCP_P_OPEN; i++"),
 ("prov", "s->state == MCP_P_OPEN && !s->refusing; i++", "!s->refusing; i++"),
 ("prov", "ok = s->state == MCP_P_OPEN && r->state == MCP_R_RUNNING;", "ok = r->state == MCP_R_RUNNING;"),
 ("prov", "ok = s->state == MCP_P_OPEN && r->state == MCP_R_RUNNING;", "ok = s->state == MCP_P_OPEN;"),
 ("prov", "if (s->head < 0) s->tail = -1;", ""),
 ("prov", "    } else if (c->state == MCP_K_DETACHED) {", "    } else if (0) {"),
 ("prov", "if (s->quarantined == 0) s->timeouts = 0;", ""),
 ("prov", "s->timeouts = 0;\n        health(s);\n        mcp_pool_enqueue", "health(s);\n        mcp_pool_enqueue"),
 ("prov", "s->lent--;\n        s->timeouts = 0;", "s->timeouts = 0;"),
 ("prov", "if (r->state == MCP_R_RUNNING) r->effect = MCP_E_DONE;", ""),
 ("prov", "(taken_too && c->state == MCP_K_TAKEN)", "(c->state == MCP_K_TAKEN)"),
 ("prov", "(taken_too && c->state == MCP_K_TAKEN)", "0"),
 ("prov", "done = s->lent == 0;", "done = 1;"),
 ("prov", "for (i = 0; i < s->ncalls && ended; i++)", "for (i = 0; i < s->ncalls; i++)"),
 ("prov", "for (i = 0; i < s->ncalls && ended; i++)", "for (i = 0; i < 0; i++)"),
 ("prov", "if (s->calls[i].state != MCP_K_FREE) idle = 0;", ""),
 ("prov", "idle = s->state != MCP_P_OPEN && s->refs == 0;", "idle = s->refs == 0;"),
 ("prov", "idle = s->state != MCP_P_OPEN && s->refs == 0;", "idle = s->state != MCP_P_OPEN;"),
 ("prov", "s->dirty = 1;", "s->dirty = 0;"),
 ("prov", "    s->dirty = 0;\n    UNLOCK(s->pool);\n    return d;", "    UNLOCK(s->pool);\n    return d;"),
 ("http", "scheme.n = 7;", "scheme.n = 7; return in_list(o, hosts) || o.n > 0;"),
 ("server", "if (!t->exposed) return;", ""),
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
        if a not in s: return "STALE", f, a, b
        open(p, "w").write(s.replace(a, b, 1))
        src = [f"{t}/src/core/mcp_{x}.c" for x in ("json", "schema", "server", "http", "pool", "prov")]
        for test in (["pool", "prov"] if f in ("pool", "prov") else ["core"]):
            subprocess.run(["cc", "-std=gnu99", "-w", "-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            "-o", t + "/t", f"{t}/tests/host/test_{test}.c", *src, "-lpthread"], check=True)
            try: rc = subprocess.run([t + "/t"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60).returncode
            except subprocess.TimeoutExpired: rc = "timeout"
            if rc: return "killed", f, a, b
        return "SURVIVED", f, a, b
    finally: shutil.rmtree(t)

ONLY = sys.argv[1:]      # optional file names
M = [m for m in M if not ONLY or m[0] in ONLY]
from concurrent.futures import ThreadPoolExecutor
res = list(ThreadPoolExecutor(os.cpu_count()).map(run, enumerate(M)))
bad = [r for r in res if r[0] != "killed"]
for r in bad: print(*r)
print(len(M), "mutants,", len(bad), "survived or stale")
sys.exit(bool(bad))
