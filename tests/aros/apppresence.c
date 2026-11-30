/* application.library as presence infrastructure (ISSUE-0016).
 * apppresence list | orphan NAME | hold NAME SECONDS | watch SECONDS | remove ID
 * orphan registers and ends normally without unregistering. Nothing here sends a
 * message to a registration whose owner may be gone. */
#include <libraries/application.h>
#include <exec/ports.h>
#include <exec/tasks.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/application.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *ApplicationBase;

/* Is this task pointer still in a system list? Read under Disable(). */
static int alive(struct Task *t)
{
    struct Node *n;
    int found = FindTask(NULL) == t;
    Disable();
    ForeachNode(&SysBase->TaskReady, n) if ((struct Task *)n == t) found = 1;
    ForeachNode(&SysBase->TaskWait, n) if ((struct Task *)n == t) found = 1;
    Enable();
    return found;
}

static void list(void)
{
    struct MinList *l = GetApplicationList();
    struct ApplicationNode *n;
    if (!l) { printf("no list\n"); return; }
    ForeachNode(l, n) {
        struct MsgPort *port = NULL;
        struct TagItem t[] = { { APPATTR_Port, (IPTR)&port }, { TAG_DONE, 0 } };
        GetApplicationAttrsA(n->appID, t);
        printf("id %lu ident %s file %s port %s owner %s\n", (unsigned long)n->appID, (char *)n->identifier,
               n->fileName ? (char *)n->fileName : "-", port ? "yes" : "no",
               port && port->mp_SigTask ? (alive(port->mp_SigTask) ? "alive" : "GONE") : "none");
    }
    FreeApplicationList(l);
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "list";
    ULONG id = 0;
    ApplicationBase = OpenLibrary((CONST_STRPTR)APPLICATIONNAME, 0);
    if (!ApplicationBase) { printf("no application.library\n"); return 20; }
    if (!strcmp(cmd, "list")) { printf("version %d.%d\n", ApplicationBase->lib_Version, ApplicationBase->lib_Revision); list(); }
    else if (!strcmp(cmd, "orphan") || !strcmp(cmd, "hold")) {
        struct TagItem t[] = { { REGAPP_URLIdentifier, (IPTR)"mcp.test" }, { REGAPP_Description, (IPTR)"probe" },
                               { REGAPP_NoIcon, TRUE }, { TAG_DONE, 0 } };
        id = RegisterApplicationA((CONST_STRPTR)argv[2], t);
        printf("%s: id %lu\n", cmd, (unsigned long)id);
        if (id && !strcmp(cmd, "hold")) {
            Delay(50 * atoi(argv[3]));
            UnregisterApplicationA(id, NULL);
            printf("unregistered\n");
        }
    } else if (!strcmp(cmd, "watch")) {
        struct TagItem t[] = { { REGAPP_URLIdentifier, (IPTR)"mcp.test" }, { REGAPP_AppNotifications, TRUE },
                               { REGAPP_NoIcon, TRUE }, { TAG_DONE, 0 } };
        struct MsgPort *port = NULL;
        struct TagItem g[] = { { APPATTR_Port, (IPTR)&port }, { TAG_DONE, 0 } };
        int left = atoi(argv[2]) * 10;
        id = RegisterApplicationA((CONST_STRPTR)"watcher", t);
        GetApplicationAttrsA(id, g);
        while (port && left-- > 0) {
            struct ApplicationMsg *m;
            while ((m = (struct ApplicationMsg *)GetMsg(port)) != NULL) {
                printf("message type %lu about %lu\n", (unsigned long)m->type, (unsigned long)m->senderAppID);
                ReplyMsg((struct Message *)m);
            }
            Delay(5);
        }
        UnregisterApplicationA(id, NULL);
    } else if (!strcmp(cmd, "remove")) {
        struct TagItem t[] = { { UNREGAPP_WaitForUnlock, FALSE }, { TAG_DONE, 0 } };
        printf("remove: %d\n", (int)UnregisterApplicationA((ULONG)atoi(argv[2]), t));
    }
    CloseLibrary(ApplicationBase);
    return 0;
}
