/* modbench MODULE [calls] - loads a provider module, measures, unloads. */
#include "../../src/core/mcp_server.h"
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <devices/timer.h>
#include <proto/timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct Device *TimerBase;
static struct timerequest tr;
static unsigned long long us(void) { struct timeval t; GetSysTime(&t); return (unsigned long long)t.tv_secs * 1000000 + t.tv_micro; }
static int text(mcp_writer *w, const char *s) { mcp_w_cstr(w, s); return 0; }
static mcp_node nodes[128];
static mcp_tool *table[1];
static mcp_server srv = { "b", "0", NULL, table, 1, 0, nodes, 128, NULL, 0 };
#define BODY "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}},\"name\":\"m_hello\",\"arguments\":{\"a\":1}}}"
int main(int argc, char **argv)
{
    int (*tw)(mcp_writer *, const char *) = text;
    static char out[2048];
    size_t ol;
    int n = argc > 2 ? atoi(argv[2]) : 100, i, st = 0;
    long before, loaded, after;
    unsigned long long t, tl;
    BPTR seg;
    mcp_tool *tool;
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&tr, 0)) return 20;
    TimerBase = tr.tr_node.io_Device;
    seg = LoadSeg((CONST_STRPTR)argv[1]);       /* warm */
    if (!seg) { printf("cannot load\n"); return 20; }
    UnLoadSeg(seg);
    printf("module %s\n", argv[1]);
    fflush(stdout);
    Delay(5);
    before = (long)AvailMem(MEMF_ANY);
    tl = us();
    seg = LoadSeg((CONST_STRPTR)argv[1]);
    tl = us() - tl;
    loaded = (long)AvailMem(MEMF_ANY);
    tool = ((mcp_tool *(*)(int (**)(mcp_writer *, const char *)))((BPTR *)BADDR(seg) + 1))(&tw);
    if (mcp_server_add_tool(&srv, tool)) { printf("refused\n"); return 20; }
    t = us();
    for (i = 0; i < n; i++) st = mcp_server_handle(&srv, NULL, NULL, BODY, sizeof BODY - 1, out, sizeof out, &ol);
    t = us() - t;
    printf("D   %8.1f us/call, status %d, %s\n", (double)t / n, st, strstr(out, "from the module") ? "ok" : "BAD");
    UnLoadSeg(seg);
    after = (long)AvailMem(MEMF_ANY);
    printf("load %lu us, memory while loaded %ld, balance %ld\n", (unsigned long)tl, before - loaded, after - before);
    CloseDevice((struct IORequest *)&tr);
    return 0;
}
