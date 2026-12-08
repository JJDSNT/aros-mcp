/* DOS pipe lifecycle proof. A packet and buffer outlive logical cancel. */
#include "../../src/transport/mcp_dos_pipe.h"
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

static char output[65536], input[32];
static int failures, checks;

#define CHECK(expr) do { checks++; if (!(expr)) { failures++; printf("FAIL %d: %s\n", __LINE__, #expr); } } while (0)

/* A synchronous control packet to the same handler proves earlier
 * requests have reached the FIFO. It does not abort either request. */
static void barrier(BPTR end)
{
    const struct FileHandle *fh = BADDR(end);
    DoPkt(fh->fh_Type, ACTION_WAIT_CHAR, fh->fh_Arg1, 0, 0, 0, 0);
    CHECK(IoErr() == ERROR_ACTION_NOT_KNOWN);
}

static struct Message *next(struct MsgPort *port)
{
    struct Message *msg;
    while (!(msg = GetMsg(port))) WaitPort(port);
    return msg;
}

static void cycle(struct MsgPort *port)
{
    mcp_dos_pipe_io rd = {0}, wr = {0};
    BPTR r1, w1, r2, w2;
    SIPTR count = -2;
    LONG error = -2;
    int sent_read, sent_write;

    if (!mcp_dos_pipe_create(&r1, &w1)) { CHECK(0); return; }
    if (!mcp_dos_pipe_create(&r2, &w2)) {
        CHECK(0);
        Close(w1);
        Close(r1);
        return;
    }
    sent_read = mcp_dos_pipe_submit(&rd, r1, MCP_DOS_PIPE_READ, input, sizeof input, port);
    sent_write = mcp_dos_pipe_submit(&wr, w2, MCP_DOS_PIPE_WRITE, output, sizeof output, port);
    CHECK(sent_read && sent_write);
    barrier(r1);
    barrier(w2);
    CHECK(!mcp_dos_pipe_submit(&rd, r1, MCP_DOS_PIPE_READ, input, sizeof input, port));
    CHECK(!mcp_dos_pipe_submit(&wr, w2, MCP_DOS_PIPE_WRITE, output, sizeof output, port));

    /* The logical owner can come to a terminal outcome before these replies. */
    CHECK(Close(w1));
    CHECK(Close(r2));
    while (rd.pending || wr.pending) {
        struct Message *msg = next(port);
        if (mcp_dos_pipe_take(&rd, msg, &count, &error)) {
            CHECK(count == 0 && error == 0);
        } else if (mcp_dos_pipe_take(&wr, msg, &count, &error)) {
            CHECK(count > 0 && count < (SIPTR)sizeof output && error == 0);
        } else CHECK(0);
    }

    /* Reusing a write lane is allowed only after return. The reader is gone. */
    if (mcp_dos_pipe_submit(&wr, w2, MCP_DOS_PIPE_WRITE, output, 1, port)) {
        CHECK(mcp_dos_pipe_take(&wr, next(port), &count, &error));
        CHECK(count == -1 && error == ERROR_OBJECT_NOT_FOUND);
    } else CHECK(0);
    CHECK(Close(r1));
    CHECK(Close(w2));
    CHECK(GetMsg(port) == NULL);
}

int main(void)
{
    struct Task *me = FindTask(NULL);
    ULONG signals = me->tc_SigAlloc;
    unsigned i;
    memset(output, 'x', sizeof output);
    for (i = 0; i < 10; i++) {
        struct MsgPort *port = CreateMsgPort();
        if (!port) { CHECK(0); break; }
        cycle(port);
        DeleteMsgPort(port);
        CHECK(me->tc_SigAlloc == signals);
    }
    printf("DOS pipe lifecycle: %d checks, %d failures\n", checks, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
