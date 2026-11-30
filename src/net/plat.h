/* What the network code needs from the system. One implementation per
 * platform; everything above is the same source on AROS and on the test host. */
#ifndef MCP_PLAT_H
#define MCP_PLAT_H
#include "../core/mcp_pool.h"

#ifdef __AROS__
#define __CONFIG_ROADSHOW__
#include <exec/types.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#else
#include <sys/types.h>
#include <sys/select.h>
#endif

#define PLAT_AGAIN (-1)
#define PLAT_ERROR (-2)
#define PLAT_WOKE  1
#define PLAT_BREAK 2
#define PLAT_MAX_WORKERS 4

int plat_init(void);                /* 0 on failure */
void plat_done(void);
const mcp_pool_ops *plat_pool_ops(void);

/* Starts n workers running fn(index); 0 on failure (none left running). */
int plat_workers_start(int n, void (*fn)(int));
void plat_worker_wait(int index);   /* until wake_workers; latched */
void plat_workers_join(void);

uint32_t plat_ms(void);             /* wraps; compare by difference */
void plat_sleep(int ms);

/* Waits for the sets, wake_owner, a break or ms (-1: none). Returns PLAT_ bits;
 * the sets are cleared when nothing is ready. */
int plat_select(int nfds, fd_set *r, fd_set *w, long ms);

/* Optional work in the owner task: called before every wait, after signals or
 * time may have passed; returns the longest wait it allows, ms, or -1. mask
 * holds extra exec signals to wake for (AROS only). */
void plat_set_tick(unsigned long mask, long (*fn)(void *), void *arg);

/* Sockets are non-blocking. ip is host order. */
int plat_listen(uint32_t ip, uint16_t port);
int plat_accept(int ls);
int plat_connect(uint32_t ip, uint16_t port);       /* in progress or done */
int plat_connected(int fd);         /* after writable: 1 ok, 0 failed */
long plat_recv(int fd, char *buf, size_t n);        /* 0: peer closed */
long plat_send(int fd, const char *buf, size_t n);
void plat_shutdown_send(int fd);
void plat_close(int fd);
int plat_fd_ok(int fd);             /* fits in fd_set */

#endif
