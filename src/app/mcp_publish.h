/* DNS-SD publication of the server through dnssd.library (M3). */
#ifndef MCP_PUBLISH_H
#define MCP_PUBLISH_H

struct plat;

typedef struct {
    const char *name;               /* instance, UTF-8, 1 to 63 bytes */
    int port;
    /* ISSUE-0013: the draft builds an https URL from the announcement, so a plaintext endpoint is
     * announced only when plain says so (a trusted bench); otherwise not at all, and said. */
    int tls, plain, plain_refused;
    void *session, *op, *msgport;
    unsigned long retry_at;
    struct plat *net;
    void *base;                     /* dnssd.library, opened at start */
    int registered;                 /* the last registration was confirmed */
    unsigned long lost;             /* registrations ended and retried */
    unsigned long registrations;    /* confirmed, in all */
    /* Optional (ISSUE-0014): slots of the endpoint's Host allowlist (hosts[slots] stays NULL)
     * that the publication fills with what it is announced under, "target:port" and each IPv4
     * "a.b.c.d:port", found by resolving its own instance after every registration and again every
     * minute. mDNS answers are not trusted for this: a name is added only if it is this machine's
     * own (gethostname() + ".local", without regard to case), an address only if it is one of its
     * interfaces', and only for its own port; anything else is counted in `refused`. All of them
     * are taken away when the registration is lost and when the publication stops, and replaced
     * when learned again, so that nothing stale stays in. Other names stay refused (DNS
     * rebinding). Filled in the owner's task, where the Host check also runs. */
    const char **hosts;
    int slots;
    char announced[5][80];
    void *rop;                      /* the resolve of its own instance */
    unsigned long rop_id;
    char instance[64];
    unsigned long learned_at;       /* when the names were last learned (plat_ms) */
    unsigned long refused;          /* announced names or addresses not this machine's */
    unsigned long follows, follows_ended;   /* resolves of its own instance begun, and ended: at most one open */
} mcp_publish;

void mcp_publish_start(mcp_publish *p, struct plat *net);
void mcp_publish_stop(mcp_publish *p);  /* safe when never started */
/* For an owner task that has a tick of its own: what the publication's tick waits for, and the
 * tick itself (returns the longest wait it allows, ms, or -1). */
unsigned long mcp_publish_mask(const mcp_publish *p);
long mcp_publish_tick(void *p);
#endif
