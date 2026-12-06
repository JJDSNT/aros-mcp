/* An ARDA client connection on AROS (ISSUE-0018, P0): bsdsocket.library of the calling task, one
 * command at a time, bounded by a deadline and cancellable by signals the caller gives. Nothing of
 * MCP. One task uses a connection: bsdsocket's base is per task. */
#ifndef ARDA_CLIENT_H
#define ARDA_CLIENT_H
#include "arda_proto.h"
#include <exec/types.h>

typedef struct {
    struct Library *sockbase;
    LONG fd;
} arda_conn;

enum { ARDA_C_OK, ARDA_C_NONET, ARDA_C_CONNECT, ARDA_C_TIMEOUT, ARDA_C_ABORTED, ARDA_C_CLOSED,
       ARDA_C_BADLINE, ARDA_C_LIMIT, ARDA_C_PROTOCOL };

/* Opens bsdsocket.library in this task and connects; ip host order. abort: signals that end the
 * wait (0: none). */
int arda_connect(arda_conn *c, ULONG ip, UWORD port, ULONG abort, LONG timeout_ms);
/* Sends one request line (checked first: refused if it could carry another command) and reads its
 * response into rx (initialised by the caller). ARDA_C_OK: rx holds it, OK or ERR. Anything else:
 * the connection must be closed. */
int arda_command(arda_conn *c, const char *line, arda_rx *rx, ULONG abort, LONG timeout_ms);
void arda_close(arda_conn *c);
#endif
