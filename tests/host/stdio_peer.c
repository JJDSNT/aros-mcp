/* Framing/protocol fixture for host and AROS. One exchange at a time.
 * The test harness owns the paired handles or input/output files. */
#include "fixture.h"
#include "../../src/core/mcp_client.h"
#include "../../src/transport/mcp_stdio.h"
#include <stdio.h>

static char input[4096], output[4097];
static mcp_stdio_rx rx;

static int receive(void)
{
    int c;
    while ((c = getchar()) != EOF) {
        char byte = (char)c;
        size_t used;
        int state = mcp_stdio_feed(&rx, &byte, 1, &used);
        if (state != MCP_STDIO_MORE) return state == MCP_STDIO_LINE ? 1 : -1;
    }
    return !ferror(stdin) && mcp_stdio_boundary(&rx) ? 0 : -1;
}

static int send_message(size_t len)
{
    size_t n = mcp_stdio_line(output, len, sizeof output);
    return n && fwrite(output, 1, n, stdout) == n && fflush(stdout) == 0;
}

static int serve(void)
{
    int ready;
    if (fx_init(3)) return 1;
    while ((ready = receive()) == 1) {
        size_t len;
        int status = mcp_server_handle(&fx, NULL, NULL, rx.buf, rx.len, output, sizeof output - 1, &len);
        if ((!len && status != 202) || (len && !send_message(len))) return 1;
    }
    return ready < 0;
}

static int request(mcp_peer *peer, int id, const char *method, const char *tool, mcp_span args,
                   int kind, mcp_doc *doc)
{
    static mcp_node nodes[512];
    mcp_span none = {NULL, 0};
    size_t len = mcp_client_message(peer, id, method, tool, args, none, output, sizeof output - 1, kind);
    int node;
    if (!send_message(len)) return -1;
    if (kind == MCP_MSG_NOTIFICATION) return 0;
    if (receive() != 1 ||
        mcp_client_message_answer(rx.buf, rx.len, id, nodes, 512, doc, &node) != MCP_C_RESULT)
        return -1;
    return node;
}

static int client(int legacy)
{
    static const char args[] = "{\n\"n\":2,\n\"s\":\"\xc3\xa9\xc3\xa9\"}";
    mcp_peer peer = { "stdio-fixture", "0", NULL, NULL, legacy, NULL, NULL, NULL };
    mcp_span none = { NULL, 0 }, call = { args, sizeof args - 1 };
    mcp_doc doc;
    int node;
    if (legacy) {
        node = request(&peer, 1, "initialize", NULL, none, MCP_MSG_INITIALIZE, &doc);
        if (node < 0 ||
            !mcp_json_str_eq(&doc, mcp_json_get(&doc, node, "protocolVersion"),
                             MCP_LEGACY_VERSION, sizeof MCP_LEGACY_VERSION - 1) ||
            request(&peer, 0, "notifications/initialized", NULL, none, MCP_MSG_NOTIFICATION, &doc) < 0)
            return 1;
    } else {
        node = request(&peer, 1, "server/discover", NULL, none, MCP_MSG_REQUEST, &doc);
        if (node < 0 || mcp_client_probe(0, MCP_C_RESULT, &doc, node) != MCP_ERA_MODERN) return 1;
    }
    node = request(&peer, 2, "tools/call", "echo", call, MCP_MSG_REQUEST, &doc);
    if (node >= 0) {
        int content = mcp_json_get(&doc, node, "structuredContent");
        int arguments = mcp_json_get(&doc, content, "args");
        return !mcp_json_str_eq(&doc, mcp_json_get(&doc, arguments, "s"), "\xc3\xa9\xc3\xa9", 4);
    }
    return 1;
}

int main(int argc, char **argv)
{
    int rc;
    mcp_stdio_init(&rx, input, sizeof input);
    if (argc == 1) rc = serve();
    else if (argc == 3 && !strcmp(argv[1], "serve")) {
        FILE *done;
        rc = serve();
        done = fopen(argv[2], "w");
        if (!done) rc = 1;
        else {
            fputs(rc ? "failed\n" : "EOF\n", done);
            if (fclose(done) != 0) rc = 1;
        }
    }
    else if (argc == 2 && !strcmp(argv[1], "modern")) rc = client(0);
    else if (argc == 2 && !strcmp(argv[1], "legacy")) rc = client(1);
    else rc = 1;
    if (rc) fputs("stdio fixture failed\n", stderr);
    return rc ? 20 : 0;
}
