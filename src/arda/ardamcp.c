/* ardamcp - the read-only diagnostics of ARDA as MCP tools, through mcp.library (ISSUE-0018, P1).
 *
 * ARDA owns the semantics (what is diagnosed and how); this program only maps a fixed list of its
 * commands to tools. ARDA stays on 127.0.0.1: this endpoint, with its policy, is the only door from
 * outside. Model C: one provider session, answered by a task of its own that keeps one connection
 * to ARDA (commands run one at a time there anyway), woken by the library's signal.
 *
 * P1: commands ARDA serves without CONTROL. P2 (memory read) and P3 (control) need ARDA started with
 * CONTROL, which gives control to anything that reaches its port, local programs included: AROS has
 * no isolation between programs, and this endpoint adds a door, it does not close that one. Off a
 * trusted bench, P2 and P3 need authentication and TLS (ISSUE-0013, ISSUE-0010). RUN, JOBS and WAIT
 * are never offered (AGENTS.md: no arbitrary shell execution); file paths only under ALLOW prefixes
 * (none by default); REBOOT only with its confirmation. No tool is listed or callable unless named in EXPOSE;
 * each says in its description what it may reveal. Arguments are bounded by the schema and their
 * characters checked here again; the ARDA client refuses any line that could carry a second
 * command. ARDA's text is data: it goes out in structuredContent, never into a description or an
 * error built here.
 *
 *   ardamcp EXPOSE/M [DIAGNOSTICS] [ALLOW prefixes] [ARDAPORT n] + mcp_secopt's options:
 *   [LISTEN a.b.c.d] [PORT n] [HOST name] [PUBLISH name] [PLAIN] [TOKENFILE file] [PLAINAUTH]
 *   [LABPLAIN] [TLSCERT file TLSKEY file] [HANDSHAKEMS n]
 * The same security options as mcpserver, from one module (ISSUE-0027): loopback by default; off
 * loopback TLS, or LABPLAIN on a lab bench (ISSUE-0010); a Bearer token from a file, refused over
 * plaintext unless PLAINAUTH (ADR 015); with TLS, PUBLISH announces it as https; a plaintext endpoint
 * is announced only with PLAIN. HOST: the name or address clients reach it by (Host check). */
#define MCP_VIA_LIB
#include "../app/mcp_build.h"
#include "../lib/mcplib_priv.h"
#include "arda_client.h"
#include "../app/mcp_secopt.h"
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct Library *McpLibBase;
static const char version[] __attribute__((used)) = MCP_VER("ardamcp 0.1 (5.12.2026)");

/* What a tool may reveal: written into its description. */
#define LOW   "Reveals: versions of the diagnostic agent only."
#define SYS   "Reveals: exact system versions, running tasks and system objects (what known flaws may apply)."
#define NET   "Reveals: network topology (addresses, hardware addresses, neighbours, routes, DNS servers)."
#define LOGS  "Reveals: whatever programs wrote to the system log (paths, names, possibly secrets)."
#define MEM   "Reveals: where code lies in memory (helps attacks on other ways in)."
#define RAW   "Reveals: the contents of memory (any data in RAM, secrets included). Needs ARDA in CONTROL mode."
#define ENV   "Reveals: an environment variable (possibly a secret). Needs ARDA in CONTROL mode."
#define FILES "Reveals: files under the allowed paths only. Needs ARDA in CONTROL mode."
#define CHANGES "Changes the system. Needs ARDA in CONTROL mode."

enum { A_NONE, A_FILTER, A_LOG, A_PROTO, A_SYMBOL, A_ADDRESS,
       A_PEEK, A_TASK, A_ENV, A_SETENV, A_BREAK, A_PATH, A_GET, A_PUT, A_REBOOT };
#define RO 1, 0                     /* read-only */
#define CH 0, 0                     /* changes, does not destroy */
#define DE 0, 1                     /* may destroy */
static const struct {
    const char *name, *cmd, *description, *schema;
    int args, ro, destructive;
} T[] = {
    { "arda_version", "VERSION", "ARDA's protocol and agent version. " LOW, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_status", "STATUS", "The diagnostic agent's own state: uptime, connections, limits. " LOW, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_sysinfo", "SYSINFO", "AROS version, CPU, clocks and system time. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_memory", "MEMORY", "Free and total memory by type, and exec's memory headers. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_tasks", "TASKS", "Tasks and processes with state, priority, stack and CPU use; optional name filter. " SYS,
      "{\"type\":\"object\",\"properties\":{\"filter\":{\"type\":\"string\",\"maxLength\":32}},\"additionalProperties\":false}", A_FILTER , RO },
    { "arda_libs", "LIBS", "Libraries in memory: name, version, open count. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_devices", "DEVICES", "Devices in memory: name, version, open count. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_resources", "RESOURCES", "Resources in memory. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_ports", "PORTS", "Public message ports and their owners. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_semaphores", "SEMAPHORES", "Public semaphores, owners and waiters. " SYS, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_log_status", "LOG STATUS", "State of the trace ring and of the log sources. " LOW, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_log_read", "LOG READ", "The newest entries of the system-wide log ring, oldest first. " LOGS,
      "{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100},"
      "\"since\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2147483647},\"source\":{\"type\":\"string\",\"enum\":[\"agent\",\"app\",\"syslog\"]}},"
      "\"additionalProperties\":false}", A_LOG , RO },
    { "arda_net_status", "NET STATUS", "TCP/IP stack summary: host name, interfaces, routes, DNS servers. " NET, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_net_interfaces", "NET INTERFACES", "Network interfaces with addresses and counters. " NET, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_net_routes", "NET ROUTES", "The routing table. " NET, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_net_arp", "NET ARP", "The ARP table: neighbours and their hardware addresses. " NET, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE , RO },
    { "arda_net_stats", "NET STATS", "IP, TCP and UDP counters of the stack. " NET,
      "{\"type\":\"object\",\"properties\":{\"protocol\":{\"type\":\"string\",\"enum\":[\"IP\",\"TCP\",\"UDP\",\"ALL\"]}},\"additionalProperties\":false}", A_PROTO , RO },
    { "arda_modules", "MODULES", "Modules known to debug.library with their address ranges; optional name filter. " MEM,
      "{\"type\":\"object\",\"properties\":{\"filter\":{\"type\":\"string\",\"maxLength\":32}},\"additionalProperties\":false}", A_FILTER , RO },
    { "arda_symbol", "SYMBOL", "The symbols at up to 8 addresses. " MEM,
      "{\"type\":\"object\",\"properties\":{\"addresses\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"maxLength\":18},\"minItems\":1,\"maxItems\":8}},"
      "\"required\":[\"addresses\"],\"additionalProperties\":false}", A_SYMBOL , RO },
    { "arda_address", "ADDRESS", "Where a symbol (or a prefix ending in *) lies; optional module. " MEM,
      "{\"type\":\"object\",\"properties\":{\"symbol\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":48},\"module\":{\"type\":\"string\",\"maxLength\":32}},"
      "\"required\":[\"symbol\"],\"additionalProperties\":false}", A_ADDRESS , RO },
    /* P2: memory read (CONTROL) */
    { "arda_peek", "PEEK", "A hex dump of up to 1024 bytes at an address (or 64-bit words with quad). " RAW,
      "{\"type\":\"object\",\"properties\":{\"address\":{\"type\":\"string\",\"maxLength\":18},\"length\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":1024},"
      "\"quad\":{\"type\":\"boolean\"}},\"required\":[\"address\"],\"additionalProperties\":false}", A_PEEK, RO },
    { "arda_stack", "STACK", "The words of a task's stack that point into code, with their symbols. " RAW,
      "{\"type\":\"object\",\"properties\":{\"task\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":32},\"max\":{\"type\":\"integer\",\"minimum\":256,\"maximum\":16384}},"
      "\"required\":[\"task\"],\"additionalProperties\":false}", A_TASK, RO },
    { "arda_backtrace", "BACKTRACE", "A waiting task's call chain from its saved context. " RAW,
      "{\"type\":\"object\",\"properties\":{\"task\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":32},\"max\":{\"type\":\"integer\",\"minimum\":256,\"maximum\":65536}},"
      "\"required\":[\"task\"],\"additionalProperties\":false}", A_TASK, RO },
    /* P3: control (CONTROL); each off unless exposed */
    { "arda_getenv", "GETENV", "The value of a global environment variable. " ENV,
      "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":64}},\"required\":[\"name\"],\"additionalProperties\":false}", A_ENV, RO },
    { "arda_setenv", "SETENV", "Sets a global environment variable, or unsets it without a value. " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":64},\"value\":{\"type\":\"string\",\"maxLength\":128}},"
      "\"required\":[\"name\"],\"additionalProperties\":false}", A_SETENV, DE },
    { "arda_log_clear", "LOG CLEAR", "Empties the diagnostic log ring. " CHANGES, "{\"type\":\"object\",\"additionalProperties\":false}", A_NONE, DE },
    { "arda_break", "BREAK", "Sends a break signal (Ctrl-C by default) to a task: it may stop. " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"task\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":32},\"signal\":{\"type\":\"string\",\"enum\":[\"C\",\"D\",\"E\",\"F\"]}},"
      "\"required\":[\"task\"],\"additionalProperties\":false}", A_BREAK, DE },
    { "arda_dir", "DIR", "The entries of a directory under an allowed path. " FILES,
      "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200}},\"required\":[\"path\"],\"additionalProperties\":false}", A_PATH, RO },
    { "arda_get", "GET", "A file under an allowed path, up to 32 KB: text when it is UTF-8, else base64. " FILES,
      "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200}},\"required\":[\"path\"],\"additionalProperties\":false}", A_GET, RO },
    { "arda_put", "PUT", "Writes a text file under an allowed path (created or truncated), up to 16 KB. " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200},\"content\":{\"type\":\"string\",\"maxLength\":16384}},"
      "\"required\":[\"path\",\"content\"],\"additionalProperties\":false}", A_PUT, DE },
    { "arda_delete", "DELETE", "Deletes a file or empty directory under an allowed path. " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200}},\"required\":[\"path\"],\"additionalProperties\":false}", A_PATH, DE },
    { "arda_mkdir", "MKDIR", "Creates a directory under an allowed path. " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200}},\"required\":[\"path\"],\"additionalProperties\":false}", A_PATH, CH },
    { "arda_reboot", "REBOOT", "Reboots the machine: everything running ends, unsaved work is lost. Needs confirm = \"reboot this machine\". " CHANGES,
      "{\"type\":\"object\",\"properties\":{\"confirm\":{\"type\":\"string\",\"maxLength\":32}},\"required\":[\"confirm\"],\"additionalProperties\":false}", A_REBOOT, DE },
};
#define NT (sizeof T / sizeof *T)

/* ALLOW: comma-separated path prefixes ("RAM:,T:"); none by default, so no path is accepted. */
static char allowbuf[256];
static const char *allow[8];
static int nallow;
static int path_ok(const char *p)
{
    int i;
    size_t k;
    for (i = 0; i < nallow; i++) {
        k = strlen(allow[i]);
        if (strncasecmp(p, allow[i], k)) continue;
        if (strstr(p, "//") || strchr(p + k, ':') || p[k] == '/') return 0;   /* no parent, no other volume */
        for (; p[k]; k++)
            if (!((p[k] >= 'A' && p[k] <= 'Z') || (p[k] >= 'a' && p[k] <= 'z') || (p[k] >= '0' && p[k] <= '9') || strchr("_.-/", p[k]))) return 0;
        return 1;
    }
    return 0;
}

static mcp_node snodes[NT][48];
static mcp_tool tools[NT];
static int ntools;
static int index_of[NT];            /* tools[i] is T[index_of[i]] */

/* ---- arguments to a command line ---- */
static int word_ok(const char *s, const char *extra)
{
    for (; *s; s++)
        if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || strchr(extra, *s))) return 0;
    return 1;
}

/* A string argument, copied and terminated; its length, or -1 when it is not a string or too long. */
static long get_str(const mcp_doc *d, int node, char *v, size_t cap)
{
    long n = mcp_json_str_copy(d, node, v, cap - 1);
    if (n < 0) return -1;
    v[n] = 0;
    return n;
}

/* NULL and the line, or a static reason the arguments are refused (not ARDA's text). */
static const char *line_for(int t, const char *args, size_t alen, char *line, size_t cap)
{
    mcp_node nodes[64];
    mcp_doc d;
    char v[64];
    int root = 0, k;
    long long n;
    snprintf(line, cap, "%s", T[t].cmd);
    if (T[t].args == A_NONE) return NULL;
    if (mcp_json_parse(args, alen, nodes, 64, &d) < 0) return "arguments are not JSON";
    switch (T[t].args) {
    case A_FILTER:
        if ((k = mcp_json_get(&d, root, "filter")) >= 0) {
            if (get_str(&d, k, v, sizeof v) < 0 || !word_ok(v, "_.-:")) return "filter: letters, digits and _ . - : only";
            if (v[0]) snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        }
        return NULL;
    case A_LOG:
        n = 50;
        if ((k = mcp_json_get(&d, root, "count")) >= 0 && mcp_json_int(&d, k, (int64_t *)&n) != MCP_INT_OK) return "count: an integer";
        snprintf(line + strlen(line), cap - strlen(line), " %lld", n);
        if ((k = mcp_json_get(&d, root, "since")) >= 0 && mcp_json_int(&d, k, (int64_t *)&n) == MCP_INT_OK)
            snprintf(line + strlen(line), cap - strlen(line), " SINCE=%lld", n);
        if ((k = mcp_json_get(&d, root, "source")) >= 0 && get_str(&d, k, v, sizeof v) > 0 && word_ok(v, ""))
            snprintf(line + strlen(line), cap - strlen(line), " SRC=%s", v);
        return NULL;
    case A_PROTO:
        if ((k = mcp_json_get(&d, root, "protocol")) >= 0 && get_str(&d, k, v, sizeof v) > 0 && word_ok(v, ""))
            snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        return NULL;
    case A_SYMBOL: {
        int a = mcp_json_get(&d, root, "addresses"), i;
        if (a < 0 || d.nodes[a].type != MCP_J_ARR) return "addresses: a list of 0x... strings";
        for (i = a + 1; i < d.nodes[a].end; i = d.nodes[i].end) {
            if (get_str(&d, i, v, sizeof v) < 3 || v[0] != '0' || (v[1] | 32) != 'x' || !word_ok(v + 2, "")) return "addresses: 0x and hexadecimal digits";
            snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        }
        return NULL;
    }
    case A_ADDRESS:
        if ((k = mcp_json_get(&d, root, "symbol")) < 0 || get_str(&d, k, v, sizeof v) < 1 || !word_ok(v, "_.*")) return "symbol: letters, digits and _ . * only";
        snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        if ((k = mcp_json_get(&d, root, "module")) >= 0) {
            if (get_str(&d, k, v, sizeof v) < 0 || !word_ok(v, "_.-")) return "module: letters, digits and _ . - only";
            if (v[0]) snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        }
        return NULL;
    case A_PEEK:
        if ((k = mcp_json_get(&d, root, "address")) < 0 || get_str(&d, k, v, sizeof v) < 3 || v[0] != '0' || (v[1] | 32) != 'x' || !word_ok(v + 2, ""))
            return "address: 0x and hexadecimal digits";
        snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        n = 256;
        if ((k = mcp_json_get(&d, root, "length")) >= 0 && mcp_json_int(&d, k, (int64_t *)&n) != MCP_INT_OK) return "length: an integer";
        snprintf(line + strlen(line), cap - strlen(line), " %lld", n);
        if ((k = mcp_json_get(&d, root, "quad")) >= 0 && d.nodes[k].type == MCP_J_TRUE) snprintf(line + strlen(line), cap - strlen(line), " Q");
        return NULL;
    case A_TASK: case A_BREAK:
        if ((k = mcp_json_get(&d, root, "task")) < 0 || get_str(&d, k, v, sizeof v) < 1 || !word_ok(v, "_.-"))
            return "task: an exact task name or 0x address, letters, digits and _ . - only";
        snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        if (T[t].args == A_TASK && (k = mcp_json_get(&d, root, "max")) >= 0) {
            if (mcp_json_int(&d, k, (int64_t *)&n) != MCP_INT_OK) return "max: an integer";
            snprintf(line + strlen(line), cap - strlen(line), " MAX=%lld", n);
        }
        if (T[t].args == A_BREAK && (k = mcp_json_get(&d, root, "signal")) >= 0 && get_str(&d, k, v, sizeof v) == 1 && word_ok(v, ""))
            snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        return NULL;
    case A_ENV: case A_SETENV:
        if ((k = mcp_json_get(&d, root, "name")) < 0 || get_str(&d, k, v, sizeof v) < 1 || !word_ok(v, "_.-/"))
            return "name: letters, digits and _ . - / only";
        snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        if (T[t].args == A_SETENV && (k = mcp_json_get(&d, root, "value")) >= 0) {
            char val[136];
            size_t i;
            if (get_str(&d, k, val, sizeof val) < 0) return "value: a string up to 128 bytes";
            for (i = 0; val[i]; i++) if ((unsigned char)val[i] < 0x20 || (unsigned char)val[i] > 0x7E) return "value: printable ASCII only";
            if (strlen(line) + strlen(val) + 2 > ARDA_MAX_LINE) return "value: too long for one request";
            if (val[0]) snprintf(line + strlen(line), cap - strlen(line), " %s", val);
        }
        return NULL;
    case A_PATH: case A_GET: case A_PUT:
        if ((k = mcp_json_get(&d, root, "path")) < 0 || get_str(&d, k, v, sizeof v) < 1) return "path: a string";
        if (!path_ok(v)) return "path: not under an allowed prefix (ALLOW), or with // : or other characters";
        snprintf(line + strlen(line), cap - strlen(line), " %s", v);
        return NULL;
    case A_REBOOT:
        if ((k = mcp_json_get(&d, root, "confirm")) < 0 || get_str(&d, k, v, sizeof v) < 0 || strcmp(v, "reboot this machine"))
            return "not rebooted: confirm must be exactly \"reboot this machine\"";
        return NULL;
    }
    return NULL;
}

/* ---- an ARDA response to JSON ---- */
struct emit { mcp_writer *w; int open; };
static void field(void *ctx, const char *k, size_t kl, const char *v, size_t vl)
{
    struct emit *e = ctx;
    char key[48];
    if (!k) return;                                         /* the tag was written by the caller */
    if (kl >= sizeof key) kl = sizeof key - 1;
    memcpy(key, k, kl); key[kl] = 0;
    mcp_w_key(e->w, key);
    mcp_w_latin1(e->w, v, vl);
}
struct tagger { char tag[32]; int has; };
static void tag_of(void *ctx, const char *k, size_t kl, const char *v, size_t vl)
{
    struct tagger *t = ctx;
    (void)kl;
    if (!k && !t->has) { if (vl >= sizeof t->tag) vl = sizeof t->tag - 1; memcpy(t->tag, v, vl); t->tag[vl] = 0; t->has = 1; }
}

/* The first key of an untagged line ("ADDR" of "ADDR=0x.. HEX=..."), or "" when it has none. */
static void first_key(const char *l, char *k, size_t cap)
{
    size_t i = 0;
    while (*l == ' ') l++;
    while (l[i] && l[i] != '=' && l[i] != ' ' && i + 1 < cap) { k[i] = l[i]; i++; }
    k[l[i] == '=' ? i : 0] = 0;
}

/* An untagged line is a record when it repeats (its first key is its untagged neighbour's: the
 * lines of PEEK, STACK, BACKTRACE, SYMBOL) or begins with ADDR; otherwise its fields are the
 * answer's own (COUNT=, TOTAL=, SP=). */
static const char *ul[8192];
static unsigned char ulrec[8192];

/* {"text": ...} or {"fields": {...}, "records": [{"tag":..., ...}], "truncated": bool} */
static void to_json(const arda_rx *rx, mcp_writer *w)
{
    struct emit e = { w, 0 };
    const char *l = NULL;
    int n = 0, i;
    mcp_w_obj(w);
    if (rx->kind == ARDA_OK_LINE) {
        mcp_w_key(w, "text");
        mcp_w_latin1(w, arda_rx_text(rx), strlen(arda_rx_text(rx)));
        mcp_w_obj_end(w);
        return;
    }
    while ((l = arda_rx_line(rx, l)) != NULL && n < 8192) {
        struct tagger t = { { 0 }, 0 };
        arda_fields(l, tag_of, &t);
        if (!t.has) ul[n++] = l;
    }
    for (i = 0; i < n; i++) {
        char k[24], o[24];
        first_key(ul[i], k, sizeof k);
        ulrec[i] = !strcmp(k, "ADDR");
        if (!ulrec[i] && k[0] && i > 0) { first_key(ul[i - 1], o, sizeof o); ulrec[i] = !strcmp(k, o); }
        if (!ulrec[i] && k[0] && i + 1 < n) { first_key(ul[i + 1], o, sizeof o); ulrec[i] = !strcmp(k, o); }
    }
    mcp_w_key(w, "fields");
    mcp_w_obj(w);
    for (i = 0; i < n; i++) if (!ulrec[i]) arda_fields(ul[i], field, &e);
    mcp_w_obj_end(w);
    mcp_w_key(w, "records");
    mcp_w_arr(w);
    i = 0;
    while ((l = arda_rx_line(rx, l)) != NULL) {             /* in ARDA's order */
        struct tagger t = { { 0 }, 0 };
        arda_fields(l, tag_of, &t);
        if (!t.has) {
            int rec = i < n && ul[i] == l ? ulrec[i] : 0;
            if (i < n && ul[i] == l) i++;
            if (!rec) continue;
        }
        mcp_w_obj(w);
        if (t.has) { mcp_w_key(w, "tag"); mcp_w_latin1(w, t.tag, strlen(t.tag)); }
        arda_fields(l, field, &e);
        mcp_w_obj_end(w);
    }
    mcp_w_arr_end(w);
    mcp_w_key(w, "truncated");
    mcp_w_bool(w, rx->truncated);
    mcp_w_obj_end(w);
}

static void base64(mcp_writer *w, const unsigned char *b, size_t n)
{
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char out[44000];
    size_t i, o = 0;
    for (i = 0; i + 2 < n && o + 4 < sizeof out; i += 3) {
        out[o++] = a[b[i] >> 2]; out[o++] = a[(b[i] & 3) << 4 | b[i + 1] >> 4];
        out[o++] = a[(b[i + 1] & 15) << 2 | b[i + 2] >> 6]; out[o++] = a[b[i + 2] & 63];
    }
    if (i < n && o + 4 < sizeof out) {
        out[o++] = a[b[i] >> 2];
        if (i + 1 < n) { out[o++] = a[(b[i] & 3) << 4 | b[i + 1] >> 4]; out[o++] = a[(b[i + 1] & 15) << 2]; }
        else { out[o++] = a[(b[i] & 3) << 4]; out[o++] = '='; }
        out[o++] = '=';
    }
    mcp_w_str(w, out, o);
}

/* Text worth giving as text: valid UTF-8 without control characters but TAB, LF and CR. */
static int utf8_ok(const unsigned char *b, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char c = b[i];
        int k = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (k < 0 || (k == 0 && c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7F) return 0;
        for (i++; k > 0; k--, i++) if (i >= n || (b[i] & 0xC0) != 0x80) return 0;
    }
    return 1;
}

/* ---- the provider task ---- */
static mcp_session *session;
static uint64_t gen;
static volatile int stopping, ended;
static struct Task *volatile provtask;
static volatile ULONG provmask;
static UWORD ardaport = 7777;
static char rxbuf[65536 + 512];
static char filebuf[32768], putbuf[16384 * 4 + 8];

static void say(mcp_pcall *c, uint64_t serial, const char *text)
{
    mcp_writer w;
    mcp_w_init(&w, c->buf, c->cap);
    mcp_w_cstr(&w, text);
    McpProvAnswer(c, &serial, (ULONG)w.len, 1);
}

static void provider(void)
{
    BYTE sig = AllocSignal(-1);
    arda_conn conn = { NULL, -1 };
    int up = 0;
    mcp_pcall *c;
    McpProvSetWake(session, &gen, FindTask(NULL), 1UL << sig);
    provmask = 1UL << sig;
    provtask = FindTask(NULL);
    for (;;) {
        while ((c = McpProvTake(session, &gen)) != NULL) {
            uint64_t serial = c->serial;
            int i, t = -1, rc = ARDA_C_CONNECT, attempt;
            size_t fsize = 0, psize = 0;
            char line[ARDA_MAX_LINE + 1];
            const char *why;
            arda_rx rx;
            mcp_writer w;
            for (i = 0; i < ntools; i++) if (c->tool == &tools[i]) t = index_of[i];
            if (t < 0) { say(c, serial, "unknown tool"); continue; }
            if ((why = line_for(t, c->buf, c->len, line, sizeof line)) != NULL) { say(c, serial, why); continue; }
            if (T[t].args == A_PUT) {                  /* the content: the argument's UTF-8, as text */
                mcp_node nodes[16];
                mcp_doc d;
                int k;
                long len = -1;
                if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0 && (k = mcp_json_get(&d, 0, "content")) >= 0)
                    len = mcp_json_str_copy(&d, k, putbuf, sizeof putbuf);
                if (len < 0) { say(c, serial, "content: a string up to 16 KB"); continue; }
                psize = (size_t)len;
            }
            for (attempt = 0; attempt < 2; attempt++) {     /* ARDA drops an idle client: one new try */
                if (!up) { up = arda_connect(&conn, 0x7F000001, ardaport, 1UL << sig, 3000) == ARDA_C_OK; if (!up) arda_close(&conn); }
                if (!up) { rc = ARDA_C_CONNECT; break; }
                arda_rx_init(&rx, rxbuf, sizeof rxbuf);
                if (T[t].args == A_GET) rc = arda_get(&conn, line + 4, filebuf, sizeof filebuf, &fsize, &rx, 0, 15000);
                else if (T[t].args == A_PUT) rc = arda_put(&conn, line + 4, putbuf, psize, &rx, 0, 15000);
                else rc = arda_command(&conn, line, &rx, 0, 10000);
                if (rc == ARDA_C_OK) break;
                arda_close(&conn);
                up = 0;
            }
            if (rc == ARDA_C_CONNECT) { say(c, serial, "ARDA is not reachable on 127.0.0.1 (is it running?)"); continue; }
            if (rc != ARDA_C_OK) {
                say(c, serial, rc == ARDA_C_LIMIT ? (T[t].args == A_GET ? "the file is larger than 32 KB" : "ARDA's answer is larger than this provider reads")
                                                   : "ARDA did not answer properly");
                continue;
            }
            if (rx.kind == ARDA_ERR) {
                char m[64];
                snprintf(m, sizeof m, "ARDA refused the command (ERR %d)", rx.code);   /* its text stays out */
                say(c, serial, m);
                continue;
            }
            mcp_w_init(&w, c->buf, c->cap);
            if (T[t].args == A_GET) {
                mcp_w_obj(&w);
                mcp_w_key(&w, "path"); mcp_w_cstr(&w, line + 4);
                mcp_w_key(&w, "size"); mcp_w_int(&w, (int64_t)fsize);
                if (utf8_ok((const unsigned char *)filebuf, fsize)) { mcp_w_key(&w, "text"); mcp_w_str(&w, filebuf, fsize); }
                else { mcp_w_key(&w, "base64"); base64(&w, (const unsigned char *)filebuf, fsize); }
                mcp_w_obj_end(&w);
            } else to_json(&rx, &w);
            if (w.err) say(c, serial, "the answer does not fit this endpoint's call buffer");
            else McpProvAnswer(c, &serial, (ULONG)w.len, 0);
        }
        if (stopping && McpProvClose(session, &gen)) break;
        Wait(1UL << sig);
    }
    arda_close(&conn);
    Forbid();
    provtask = NULL;
    FreeSignal(sig);
    ended = 1;
}

/* DIAGNOSTICS: every P1 tool (read-only, no memory reading, no control), named as a class so that
 * a command line stays within AmigaDOS's length; the others are still exposed only by name. */
#define TEMPLATE "EXPOSE/M,ARDAPORT/K/N,ALLOW/K,DIAGNOSTICS/S," MCP_SECOPT_TEMPLATE
enum { O_EXPOSE, O_ARDAPORT, O_ALLOW, O_DIAG, O_SEC, O_N = O_SEC + SO_COUNT };

int main(void)
{
    IPTR o[O_N] = { 0 };
    struct RDArgs *rd = ReadArgs(TEMPLATE, o, NULL);
    const char *why = NULL;
    unsigned i;
    char **e;
    APTR ep = NULL;
    struct mcp_secopt so;
    if (!rd) { PrintFault(IoErr(), "ardamcp"); return 20; }
    if ((why = mcp_secopt_read(&so, &o[O_SEC], 8780))) {
        mcp_secopt_done(&so);
        printf("ardamcp: %s\n", why);
        FreeArgs(rd);
        return 20;
    }
    if (o[O_ARDAPORT]) ardaport = (UWORD)*(LONG *)o[O_ARDAPORT];
    if (o[O_ALLOW]) {                                       /* "RAM:,T:" */
        char *p = allowbuf, *q;
        snprintf(allowbuf, sizeof allowbuf, "%s", (char *)o[O_ALLOW]);
        while (p && *p && nallow < 8) {
            q = strchr(p, ',');
            if (q) *q++ = 0;
            if (*p && strchr(p, ':')) allow[nallow++] = p;
            p = q;
        }
    }
    for (i = 0; i < NT; i++)                                /* only what is named is listed or callable */
        for (e = (char **)o[O_EXPOSE]; ; e++) {
            int named = e && *e && !strcmp(*e, T[i].name);
            int diag = (!e || !*e) && o[O_DIAG] && T[i].ro && T[i].args <= A_ADDRESS && strcmp(T[i].name, "arda_modules")
                       && strcmp(T[i].name, "arda_symbol") && strcmp(T[i].name, "arda_address");
            if (!named && !diag) { if (!e || !*e) break; continue; }
            {
                mcp_tool *t = &tools[ntools];
                t->name = T[i].name; t->description = T[i].description; t->input_schema = T[i].schema;
                t->schema_nodes = snodes[ntools]; t->schema_cap = 48; t->exposed = 1;
                t->read_only = T[i].ro; t->destructive = T[i].destructive;
                index_of[ntools++] = (int)i;
            }
            break;
        }
    if (!ntools) { mcp_secopt_done(&so); printf("ardamcp: no tool exposed (EXPOSE names them)\n"); FreeArgs(rd); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { mcp_secopt_done(&so); printf("no mcp.library\n"); FreeArgs(rd); return 20; }
    {
        struct TagItem sec[MCP_SECOPT_TAGS];
        struct TagItem t[] = { { MCPA_Name, (IPTR)"arda" }, { MCPA_Version, (IPTR)"0.1" },
                               { MCPA_Instructions, (IPTR)"Read-only diagnostics of an AROS system, by its ARDA agent." },
                               { MCPA_Conns, 3 }, { MCPA_Out, 131072 }, { MCPA_Nodes, 4096 }, { MCPA_MaxTools, 1 }, { MCPA_SchemaNodes, 8 },
                               { MCPA_Sessions, 1 }, { MCPA_SessionCalls, 3 }, { MCPA_CallBytes, 65536 },
                               { MCPA_RunMs, 15000 },
                               { MCPA_Error, (IPTR)&why }, { TAG_MORE, (IPTR)sec } };
        mcp_secopt_tags(&so, sec);
        ep = McpEpCreate(t);
    }
    mcp_secopt_done(&so);                                   /* copied into the endpoint's block */
    if (ep && !(why = (const char *)McpEpStart(ep))) {
        struct TagItem st[] = { { MCPS_Name, (IPTR)"arda" }, { MCPS_Tools, (IPTR)tools }, { MCPS_ToolCount, (IPTR)ntools },
                                { MCPS_Error, (IPTR)&why }, { TAG_DONE, 0 } };
        session = McpEpSessionOpen(ep, st);
        if (session && McpEpSessionGen(session, &gen)) {
            struct TagItem pt[] = { { NP_Entry, (IPTR)provider }, { NP_Name, (IPTR)"ardamcp provider" }, { NP_StackSize, 24576 }, { TAG_DONE, 0 } };
            if (CreateNewProc(pt)) {
                printf("ardamcp: %d tools on port %ld%s%s%s\n", ntools, (long)so.port, so.a[SO_TLSCERT] ? ", tls" : "",
                       so.a[SO_TOKENFILE] ? ", bearer" : "",
                       !o[O_SEC + SO_PUBLISH] ? "" : so.a[SO_TLSCERT] || so.a[SO_PLAIN] ? ", to be published"
                       : ", not published (plaintext without PLAIN)");
                Wait(SIGBREAKF_CTRL_C);
                stopping = 1;
                for (i = 0; i < 300 && !ended; i++) {
                    Forbid();
                    if (provtask) Signal(provtask, provmask);
                    Permit();
                    Delay(1);
                }
            } else why = "no provider process";
        }
    }
    if (ep) {
        McpEpStop(ep);
        printf("ardamcp: done %lu, published %lu\n", (unsigned long)McpEpQuery(ep, MCPE_DONE), (unsigned long)McpEpQuery(ep, MCPE_REGISTRATIONS));
        if (o[O_SEC + SO_TOKENFILE]) printf("auth: bearer, refused %lu\n", (unsigned long)McpEpQuery(ep, MCPE_AUTH_REFUSED));
        if (McpEpQuery(ep, MCPE_TLS))
            printf("tls: handshakes %lu, failed %lu\n", (unsigned long)McpEpQuery(ep, MCPE_TLS_HANDSHAKES),
                   (unsigned long)McpEpQuery(ep, MCPE_TLS_FAILED));
        if (!McpEpDispose(ep)) printf("ardamcp: endpoint kept (a session is still pinned)\n");
    }
    if (why) printf("ardamcp: %s\n", why);
    CloseLibrary(McpLibBase);
    FreeArgs(rd);
    return why ? 20 : 0;
}
