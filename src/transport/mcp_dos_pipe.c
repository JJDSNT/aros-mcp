#include "mcp_dos_pipe.h"
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

int mcp_dos_pipe_create(BPTR *reader, BPTR *writer)
{
    UBYTE name[128];
    *reader = 0;
    *writer = Open((CONST_STRPTR)"PIPE:*", MODE_NEWFILE);
    if (!*writer) return 0;
    if (NameFromFH(*writer, name, sizeof name)) *reader = Open(name, MODE_OLDFILE);
    if (*reader) return 1;
    Close(*writer);
    *writer = 0;
    return 0;
}

int mcp_dos_pipe_submit(mcp_dos_pipe_io *io, BPTR end, int direction,
                        void *buf, LONG length, struct MsgPort *reply)
{
    const struct FileHandle *fh;
    struct StandardPacket *wire = &io->wire;
    if (io->pending || !end || !buf || length <= 0 || !reply ||
        reply->mp_SigTask != FindTask(NULL) ||
        (direction != MCP_DOS_PIPE_READ && direction != MCP_DOS_PIPE_WRITE))
        return 0;
    fh = BADDR(end);
    if (!fh->fh_Type) return 0;
    memset(wire, 0, sizeof *wire);
    wire->sp_Msg.mn_Node.ln_Name = (char *)&wire->sp_Pkt;
    wire->sp_Msg.mn_Length = sizeof wire->sp_Msg;
    wire->sp_Pkt.dp_Link = &wire->sp_Msg;
    wire->sp_Pkt.dp_Type = direction == MCP_DOS_PIPE_READ ? ACTION_READ : ACTION_WRITE;
    wire->sp_Pkt.dp_Arg1 = fh->fh_Arg1;
    wire->sp_Pkt.dp_Arg2 = (SIPTR)buf;
    wire->sp_Pkt.dp_Arg3 = length;
    io->pending = 1;
    SendPkt(&wire->sp_Pkt, fh->fh_Type, reply);
    return 1;
}

int mcp_dos_pipe_take(mcp_dos_pipe_io *io, const struct Message *msg, SIPTR *count, LONG *error)
{
    if (!io->pending || msg != &io->wire.sp_Msg) return 0;
    *count = io->wire.sp_Pkt.dp_Res1;
    *error = io->wire.sp_Pkt.dp_Res2;
    io->pending = 0;
    return 1;
}
