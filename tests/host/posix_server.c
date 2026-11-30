/* Test harness only: one connection at a time on loopback. Not shipped. */
#define _POSIX_C_SOURCE 200809L
#include "fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static void send_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t k = write(fd, p, n);
        if (k <= 0) return;
        p += k;
        n -= (size_t)k;
    }
}

static void serve(int fd, const mcp_http_config *cfg)
{
    static char in[8192 + 16384], out[16384];
    char h[MCP_HTTP_HEAD_MAX];
    size_t len = 0, ol = 0;
    long e = 0;
    int st;
    mcp_http_req q;
    ssize_t k;
    while ((e = mcp_http_head_end(in, len)) == 0) {
        if (len >= 8192) { st = 431; goto reply; }
        k = read(fd, in + len, 8192 - len);
        if (k <= 0) return;
        len += (size_t)k;
    }
    if (e < 0) { st = 400; goto reply; }
    st = mcp_http_parse(cfg, in, (size_t)e, &q);
    if (st) goto reply;
    if (q.expect_continue) send_all(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
    while (len < (size_t)e + q.content_length) {
        k = read(fd, in + len, (size_t)e + q.content_length - len);
        if (k <= 0) return;
        len += (size_t)k;
    }
    st = mcp_server_handle(&fx, &q.meta, NULL, in + e, q.content_length, out, sizeof out, &ol);
reply:
    send_all(fd, h, mcp_http_head(h, st, ol));
    send_all(fd, out, ol);
    shutdown(fd, SHUT_WR);
    while (read(fd, in, sizeof in) > 0) ;
}

int main(int argc, char **argv)
{
    int port = argc > 1 ? atoi(argv[1]) : 8765, one = 1, s = socket(AF_INET, SOCK_STREAM, 0);
    char h1[32], h2[32], o1[40];
    const char *hosts[] = { h1, h2, NULL }, *origins[] = { o1, NULL };
    mcp_http_config cfg = { "/mcp", origins, hosts, 16384 };
    struct sockaddr_in a;
    const char *err = fx_init(8);
    if (err) { fprintf(stderr, "%s\n", err); return 1; }
    sprintf(h1, "127.0.0.1:%d", port);
    sprintf(h2, "localhost:%d", port);
    sprintf(o1, "http://localhost:%d", port);
    signal(SIGPIPE, SIG_IGN);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16)) { perror("listen"); return 1; }
    for (;;) {
        struct timeval tv = { 5, 0 };
        int fd = accept(s, NULL, NULL);
        if (fd < 0) continue;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        serve(fd, &cfg);
        close(fd);
    }
}
