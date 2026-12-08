/* Private AROS DOS-pipe I/O. Exec reply ports here belong to DOS packet I/O. */
#ifndef MCP_DOS_PIPE_H
#define MCP_DOS_PIPE_H
#include <dos/dosextens.h>
#include <exec/ports.h>

typedef struct {
    struct StandardPacket wire;
    int pending;
} mcp_dos_pipe_io;

enum { MCP_DOS_PIPE_READ, MCP_DOS_PIPE_WRITE };

/* Creates two independently owned anonymous PIPE: ends, or leaves both zero. */
int mcp_dos_pipe_create(BPTR *reader, BPTR *writer);

/* Zero-initialize the lane before its first use. Only the reply port owner
 * submits and takes replies. One packet per lane, multiple lanes per port.
 * Until the reply is taken, the binding retains the lane, buffer, submitted
 * handle and reply port. An independently owned opposite end may be closed. */
int mcp_dos_pipe_submit(mcp_dos_pipe_io *io, BPTR end, int direction,
                        void *buf, LONG length, struct MsgPort *reply);
int mcp_dos_pipe_take(mcp_dos_pipe_io *io, const struct Message *msg,
                      SIPTR *count, LONG *error);

#endif
