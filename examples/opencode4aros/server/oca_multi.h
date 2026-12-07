/* oca_multi - the OpenCode bridge for several remote MCP servers at once (ISSUE-0024 O8(b), O9).
 *
 * Each server the program bridges is an attachment: the engine's client-MCP WebSocket under the
 * attachment's name (oca_link), served by its own oca_core (catalog, slots, generations, outcomes),
 * while the calls run through one mcp_hub shared by all (src/net/mcp_hub: the workers, each
 * server's state, TLS, token, backoff and bounds). The engine's credential (the password, or the
 * pairing session token) is shared; each server's own token is its own.
 *
 * Independence. An attachment follows its server: it is attached to the engine only while the hub
 * has the server READY with a catalog that kept some selected tools; a new catalog generation (the
 * server came back) reconnects that attachment alone, so the engine lists its tools again. A server
 * refused (401, TLS) stops its attachment only; an engine link that ends backs off (0.5 s to 10 s)
 * for that attachment only; a 401 from the engine stops the attachment that got it.
 *
 * Tasks. oca_multi_run() runs in the net task, which owns the plat, the hub, the cores and the
 * links. Commands (add, remove, quit) come from any task once it is up: they are copied into a
 * bounded queue under the plat's lock and wake the net task. Events are delivered in the net task;
 * their strings live only during the event. No credential is ever put in an event. */
#ifndef OCA_MULTI_H
#define OCA_MULTI_H
#include "oca_core.h"
#include "oca_link.h"
#include "../../../src/net/mcp_hub.h"

#define OCA_MULTI_CMDS 8
#define OCA_MULTI_TOOLS 400

typedef struct {
    const char *name;               /* the attachment's name, also the hub server's: [A-Za-z0-9_-] */
    const char *tools;              /* comma-separated selection, or "*": all it lists (at most OCA_NAMES_MAX) */
    mcp_hub_server server;          /* its name is taken from above */
} oca_att_cfg;

enum { OCA_A_FREE, OCA_A_WAITING, OCA_A_CONNECTING, OCA_A_ATTACHED, OCA_A_BACKOFF, OCA_A_STOPPED, OCA_A_REMOVING };

/* OCA_EV_* from an attachment's core, or OCA_MEV_ATT (an attachment's state) / OCA_MEV_SERVER (its
 * server's, from the hub) / OCA_MEV_REMOVED. */
enum { OCA_MEV_ATT = 100, OCA_MEV_SERVER, OCA_MEV_REMOVED };
typedef struct {
    const char *att;                /* the attachment's name */
    int index;                      /* its index, stable while it exists */
    int state;                      /* OCA_MEV_ATT: OCA_A_*; OCA_MEV_SERVER: MCP_HUB_S_* */
    oca_event e;                    /* e.kind: OCA_EV_* or OCA_MEV_*; e.text: readable */
} oca_mevent;

typedef struct {
    const char *engine;             /* http://host:port */
    const char *dir;                /* location[directory], or NULL */
    const char *password;           /* the engine's, or a pairing session token; NULL none */
    const char *engine_ca;          /* PEM file for a wss:// engine, or NULL */
    int max_servers;                /* 1..MCP_HUB_MAX; 0: MCP_HUB_DEFAULT */
    int workers;                    /* 1..PLAT_MAX_WORKERS; 0: 2 */
    void (*event)(void *ctx, const oca_mevent *e);
    void *event_ctx;
} oca_multi_cfg;

typedef struct oca_att oca_att;
typedef struct {
    char *name, *tools, *ca;        /* copies (ca allocated); the rest of server copied by value */
    char sname[MCP_HUB_NAME], path[MCP_HUB_PATH], host[MCP_HUB_HOST], tname[MCP_HUB_HOST], token[MCP_HUB_TOKEN];
    char nbuf[MCP_HUB_NAME], tbuf[OCA_MULTI_TOOLS];
    oca_att_cfg cfg;
    int kind;                       /* 1 add, 2 remove */
} oca_multi_cmd;

typedef struct {
    oca_multi_cfg cfg;
    plat net;
    mcp_hub *hub;
    void *hubmem;
    int up, quit;                   /* atomic */
    oca_att *att[MCP_HUB_MAX];
    oca_multi_cmd cmd[OCA_MULTI_CMDS];
    int ncmd;
    size_t bytes;                   /* the attachments' blocks */
} oca_multi;

/* Runs until quit; in the net task. 0 normal end, -1 could not start. */
int oca_multi_run(oca_multi *m, const oca_multi_cfg *cfg);
/* From any task, once up. 0 queued, -1 not up, the queue full, or a string too long. */
int oca_multi_add(oca_multi *m, const oca_att_cfg *a);
int oca_multi_remove(oca_multi *m, const char *name);
int oca_multi_quit(oca_multi *m);
int oca_multi_up(oca_multi *m);
const char *oca_att_state_name(int state);
size_t oca_att_size(void);          /* one attachment's block: core, link and the rest */
#endif
