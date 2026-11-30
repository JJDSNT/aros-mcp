/* ARexx: commands that cannot be taken back. */
#include "prov.h"
#include <rexx/storage.h>
static struct RxsLib *RexxSysBase;
#include <proto/rexxsyslib.h>

/* The commands are listed here and nowhere else: no text of a client reaches the port. */
static const struct { const char *name, *text; } commands[] = {
    { "VERSION", "VERSION" }, { "SLOW", "SLOW" }, { "KEEP", "KEEP" }, { "DIE", "DIE" }, { "NOSUCH", "NOSUCH" },
    { "HOSTNAME", "QUERY HOSTNAME" },           /* AROSTCP, whose port also takes KILL */
    { "BAD", "QUERY NOSUCH" },
};
#define NCOMMANDS ((int)(sizeof commands / sizeof commands[0]))
static mcp_node sn[48];
static mcp_tool tools[1] = {
    { "app_command", 0, "Sends one of a few described commands to one ARexx port.",
      "{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"enum\":[\"VERSION\",\"SLOW\",\"KEEP\",\"DIE\",\"NOSUCH\",\"HOSTNAME\",\"BAD\"]}},\"required\":[\"command\"],\"additionalProperties\":false}",
      sn, 48, 0, 1, 0, 0, { 0, 0, 0 } },
};
typedef struct { struct RexxMsg *m; mcp_pcall *c; uint64_t serial; } cmd;

static int send_command(struct MsgPort *reply, cmd *k, const char *text)
{
    struct MsgPort *host;
    k->m = RexxSysBase ? CreateRexxMsg(reply, 0, 0) : 0;
    if (!k->m) return 0;
    k->m->rm_Args[0] = (IPTR)CreateArgstring((STRPTR)text, length(text));
    k->m->rm_Action = RXCOMM | 1 << RXFB_RESULT;
    Forbid();
    host = k->m->rm_Args[0] ? FindPort((CONST_STRPTR)api->arg) : 0;
    if (host) PutMsg(host, &k->m->rm_Node);
    Permit();
    if (host) return 1;
    if (k->m->rm_Args[0]) DeleteArgstring((UBYTE *)k->m->rm_Args[0]);
    DeleteRexxMsg(k->m);
    k->m = 0;
    return 0;
}

static void run(void)
{
    BYTE sig = AllocSignal(-1);
    struct MsgPort *reply = CreateMsgPort();
    struct Message *msg;
    cmd k[NCALLS];
    mcp_pcall *c;
    int i;
    for (i = 0; i < NCALLS; i++) { k[i].m = 0; k[i].c = 0; }
    RexxSysBase = (struct RxsLib *)OpenLibrary((CONST_STRPTR)"rexxsyslib.library", 0);
    begin(sig);
    for (;;) {
        while ((c = api->take(session, gen)) != 0) {
            mcp_node nodes[16];
            mcp_doc d;
            int v = -1, n;
            for (i = 0; i < NCALLS && k[i].c; i++) ;
            k[i].c = c; k[i].serial = c->serial;
            if (mcp_json_parse(c->buf, c->len, nodes, 16, &d) >= 0) v = mcp_json_get(&d, 0, "command");
            for (n = 0; n < NCOMMANDS && (v < 0 || !mcp_json_str_eq(&d, v, commands[n].name, length(commands[n].name))); n++) ;
            if (n < NCOMMANDS && send_command(reply, &k[i], commands[n].text)) { counts[2]++; continue; }
            say(c, c->serial, "error", n < NCOMMANDS ? "the application is not there" : "not a described command", 1);
            k[i].c = 0;
        }
        /* The message, its strings and this port belong to the application until it replies:
         * nothing of them goes before, whether anybody still waits for the answer or not. */
        while ((msg = GetMsg(reply)) != 0)
            for (i = 0; i < NCALLS; i++)
                if (k[i].m && (struct Message *)k[i].m == msg) {
                    LONG rc = k[i].m->rm_Result1;
                    UBYTE *r2 = (UBYTE *)k[i].m->rm_Result2;
                    if (rc) say(k[i].c, k[i].serial, "error", rc >= 20 ? "failure" : rc >= 10 ? "error" : "warning", 1);
                    else say(k[i].c, k[i].serial, "result", r2 ? (char *)r2 : "", 0);
                    if (!rc && r2) DeleteArgstring(r2);
                    DeleteArgstring((UBYTE *)k[i].m->rm_Args[0]);
                    DeleteRexxMsg(k[i].m);
                    k[i].m = 0; k[i].c = 0; counts[2]--;
                }
        if (stopping && api->close(session, gen)) break;
        Wait(1UL << sig | 1UL << reply->mp_SigBit);
    }
    if (RexxSysBase) CloseLibrary((struct Library *)RexxSysBase);
    DeleteMsgPort(reply);
    end(sig);
}

PROVIDER(rexx_provider, tools, 1)
