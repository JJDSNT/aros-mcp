/* tlscall CAFILE IP PORT - ISSUE-0013 T4: client TLS through mcp.library (and mcptls.library, which
 * it opens for a call with MCPC_TlsCA). The host (tests/aros/tlscall_host.py) serves at IP:
 *   PORT    a certificate signed by the CA in CAFILE, for hostbox.local and IP
 *   PORT+1  the same CA, expired
 *   PORT+2  another CA
 *   PORT+3  accepts and never answers (a stalled handshake)
 *   PORT+4  plaintext HTTP
 * Checks verification (name, address, authority, dates), the deadline and a cancel from another task
 * during the handshake, one outcome a run, memory back after repeated runs, no TLS instance left
 * after the runs, and mcptls.library expunged once no call holds it. */
#define MCP_VIA_LIB
#include "../../src/lib/mcplib_priv.h"
#include "../../src/tls/mcptls.h"
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *McpLibBase;
static int fails;
static char *ca;
static ULONG ip;
static int port;
#define CHECK(c, ...) do { int c_ = !!(c); printf("%s ", c_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!c_) fails++; } while (0)

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)n + 1)) != NULL) {
        if (fread(b, 1, (size_t)n, f) == (size_t)n) b[n] = 0;
        else { free(b); b = NULL; }
    }
    fclose(f);
    return b;
}

static APTR make(int p, const char *name, long timeout)
{
    const char *why = NULL;
    struct TagItem t[] = { { MCPC_Address, ip }, { MCPC_Port, (IPTR)p }, { MCPC_TimeoutMs, (IPTR)timeout },
                           { MCPC_Name, (IPTR)"tlscall" }, { MCPC_TlsCA, (IPTR)ca },
                           { name ? MCPC_TlsName : TAG_IGNORE, (IPTR)name }, { MCPC_Error, (IPTR)&why }, { TAG_DONE, 0 } };
    APTR c = McpCallCreate(t);
    if (!c) printf("info create: %s\n", why ? why : "?");
    return c;
}

static const char *why(APTR c)
{
    const char *w = (const char *)McpCallQuery(c, MCPQC_TLS_WHY);
    return w ? w : "-";
}

/* One run; the outcome, with the reason and elapsed time printed. */
static LONG run(APTR c, const char *what)
{
    LONG rc = McpCallRun(c, "tools/list", NULL, NULL);
    printf("info %s: outcome %ld, %lu ms, effect %lu, why: %s\n", what, (long)rc, (unsigned long)McpCallQuery(c, MCPQC_ELAPSED),
           (unsigned long)McpCallQuery(c, MCPQC_EFFECT), why(c));
    return rc;
}

static LONG instances(void)
{
    struct Library *t = OpenLibrary(MCPTLS_NAME, 0);
    LONG n = -1;
    if (t) { n = (LONG)TlsQuery(t, NULL, MCPTLS_Q_INSTANCES); CloseLibrary(t); }
    return n;
}

static int loaded(void)
{
    struct Node *n;
    Forbid();
    n = FindName(&SysBase->LibList, MCPTLS_NAME);
    Permit();
    return n != NULL;
}

/* ---- another task that cancels the run it sees running ---- */
static struct { APTR call; int ticks; volatile LONG result; volatile int done; } other;
static void other_entry(void)
{
    uint64_t turn = 0;
    int i;
    for (i = 0; i < 500 && !McpCallQuery(other.call, MCPQC_RUNNING); i++) Delay(1);
    McpCallTurn(other.call, &turn);
    Delay(other.ticks);
    other.result = McpCallCancel(other.call, &turn);
    Forbid();
    other.done = 1;
}

int main(int argc, char **argv)
{
    APTR c;
    LONG rc;
    ULONG before, after;
    int i, ok;
    unsigned a, b, cc, d;
    if (argc < 4 || sscanf(argv[2], "%u.%u.%u.%u", &a, &b, &cc, &d) != 4) { printf("usage: tlscall CAFILE IP PORT\n"); return 20; }
    ip = (ULONG)a << 24 | (ULONG)b << 16 | (ULONG)cc << 8 | d;
    port = atoi(argv[3]);
    if (!(ca = slurp(argv[1]))) { printf("no CA file\n"); return 20; }
    if (!(McpLibBase = OpenLibrary("mcp.library", 0))) { printf("no mcp.library\n"); return 20; }

    c = make(port, "hostbox.local", 30000);
    CHECK(c != NULL, "a TLS call created (mcptls.library opened)");
    if (!c) return 20;
    rc = run(c, "name verified");
    CHECK(rc == MCPR_OK && McpCallQuery(c, MCPQC_KIND) == 1, "hostbox.local verified against the certificate: an answer");
    rc = run(c, "again");
    CHECK(rc == MCPR_OK, "the same call again (a new client in the run)");
    before = AvailMem(MEMF_ANY);
    for (i = 0, ok = 1; i < 5; i++) ok &= McpCallRun(c, "tools/list", NULL, NULL) == MCPR_OK;
    after = AvailMem(MEMF_ANY);
    CHECK(ok && after + 4096 >= before, "5 more runs answered; free memory %lu before, %lu after", (unsigned long)before, (unsigned long)after);
    McpCallDispose(c);

    c = make(port, NULL, 30000);            /* the name defaults to the address */
    rc = run(c, "address verified");
    CHECK(rc == MCPR_OK, "the address verified against the IP subjectAltName");
    McpCallDispose(c);

    c = make(port, "other.example", 30000);
    rc = run(c, "wrong name");
    CHECK(rc == MCPR_TLS && strstr(why(c), "does not name") && McpCallQuery(c, MCPQC_EFFECT) == MCPF_NONE,
          "another name: refused, nothing sent (flags %lx)", (unsigned long)McpCallQuery(c, MCPQC_TLS_FLAGS));
    McpCallDispose(c);

    c = make(port + 1, "hostbox.local", 30000);
    rc = run(c, "expired");
    CHECK(rc == MCPR_TLS && strstr(why(c), "expired"), "an expired certificate: refused");
    McpCallDispose(c);

    c = make(port + 2, "hostbox.local", 30000);
    rc = run(c, "untrusted");
    CHECK(rc == MCPR_TLS && strstr(why(c), "trusted authority"), "another authority: refused");
    McpCallDispose(c);

    c = make(port + 3, "hostbox.local", 3000);
    rc = run(c, "stalled");
    CHECK(rc == MCPR_TIMEOUT && McpCallQuery(c, MCPQC_ELAPSED) >= 2800 && McpCallQuery(c, MCPQC_ELAPSED) < 4500,
          "a stalled handshake: ends at the call's deadline (3 s)");
    McpCallDispose(c);

    c = make(port + 3, "hostbox.local", 30000);
    {
        struct TagItem t[] = { { NP_Entry, (IPTR)other_entry }, { NP_Name, (IPTR)"tlscall other" }, { NP_StackSize, 16384 }, { TAG_DONE, 0 } };
        other.call = c; other.ticks = 25; other.result = -1; other.done = 0;
        if (!CreateNewProc(t)) other.done = 1;
    }
    rc = run(c, "cancelled");
    for (i = 0; i < 500 && !other.done; i++) Delay(1);
    CHECK(rc == MCPR_CANCELLED && other.result == 1 && McpCallQuery(c, MCPQC_ELAPSED) < 2500,
          "cancelled from another task during the handshake: at once (cancel %ld)", (long)other.result);
    McpCallDispose(c);

    c = make(port + 4, "hostbox.local", 30000);
    rc = run(c, "plaintext");
    CHECK(rc == MCPR_TLS && strstr(why(c), "before the certificate"), "a plaintext server: refused before any certificate");
    McpCallDispose(c);

    CHECK(instances() == 0, "no TLS instance left after the runs");
    CHECK(loaded(), "mcptls.library still in memory while unused, as any library");
    AllocMem(0x7ffffff0, MEMF_PUBLIC);      /* fails, and makes exec expunge what is unused */
    CHECK(!loaded(), "mcptls.library expunged once no call holds it");

    CloseLibrary(McpLibBase);
    free(ca);
    printf("%d failures\n", fails);
    return fails ? 10 : 0;
}
