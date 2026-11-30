/* DNS-SD publication of the server through dnssd.library (M3). */
#ifndef MCP_PUBLISH_H
#define MCP_PUBLISH_H

struct plat;

typedef struct {
    const char *name;               /* instance, UTF-8, 1 to 63 bytes */
    int port;
    void *session, *op, *msgport;
    unsigned long retry_at;
    struct plat *net;
} mcp_publish;

void mcp_publish_start(mcp_publish *p, struct plat *net);
void mcp_publish_stop(mcp_publish *p);  /* safe when never started */
#endif
