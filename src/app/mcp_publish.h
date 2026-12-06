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
    void *base;                     /* dnssd.library, opened at start */
    int registered;                 /* the last registration was confirmed */
    unsigned long lost;             /* registrations ended and retried */
    unsigned long registrations;    /* confirmed, in all */
} mcp_publish;

void mcp_publish_start(mcp_publish *p, struct plat *net);
void mcp_publish_stop(mcp_publish *p);  /* safe when never started */
/* For an owner task that has a tick of its own: what the publication's tick waits for, and the
 * tick itself (returns the longest wait it allows, ms, or -1). */
unsigned long mcp_publish_mask(const mcp_publish *p);
long mcp_publish_tick(void *p);
#endif
