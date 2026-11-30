/* connprobe PORT N [DRAIN] [PORTS k] - DRAIN: reads the answer to its end, so that the
 * connection closes in order. PORTS: own local ports, cycling through k of them.
 * repeated connections to 127.0.0.1, using bsdsocket alone.
 * Each: connect, wait until writable, send a request, wait for the answer, close. When a
 * wait runs out (3 s) it says what the socket looks like at that moment. */
#define __CONFIG_ROADSHOW__
#include <exec/types.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/socket.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct Library *SocketBase;
static int wait_fd(LONG s, int wr, int ms)
{
    fd_set r, w;
    struct timeval tv;
    ULONG mask = 0;
    FD_ZERO(&r); FD_ZERO(&w);
    FD_SET(s, wr ? &w : &r);
    tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
    return WaitSelect(s + 1, &r, &w, NULL, &tv, &mask);
}
int main(int argc, char **argv)
{
    static const char req[] = "GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    int n = atoi(argv[2]), block = 0, drain = 0, ports = 0, wrong = 0, i, wc = 0, wr = 0, ok = 0, other = 0;
    char b[512];
    for (i = 3; i < argc; i++) { if (!strcmp(argv[i], "DRAIN")) drain = 1; else if (!strcmp(argv[i], "PORTS")) ports = atoi(argv[i + 1]); }
    setvbuf(stdout, NULL, _IONBF, 0);
    SocketBase = OpenLibrary("bsdsocket.library", 4);
    for (i = 0; i < n && wc + wr < 8; i++) {
        struct sockaddr_in a, l;
        LONG s = socket(AF_INET, SOCK_STREAM, 0), one = 1, rc, e, k;
        socklen_t len = sizeof l;
        memset(&a, 0, sizeof a);
        a.sin_len = sizeof a; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7F000001); a.sin_port = htons(atoi(argv[1]));
        if (ports) {
            struct sockaddr_in me;
            memset(&me, 0, sizeof me);
            me.sin_len = sizeof me; me.sin_family = AF_INET; me.sin_port = htons(20000 + i % ports);
            setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
            if (bind(s, (struct sockaddr *)&me, sizeof me)) { wrong++; CloseSocket(s); continue; }
        }
        if (!block) IoctlSocket(s, FIONBIO, (char *)&one);
        rc = connect(s, (struct sockaddr *)&a, sizeof a);
        e = rc ? Errno() : 0;
        if (rc && e != EINPROGRESS) { other++; CloseSocket(s); continue; }
        if (!block && wait_fd(s, 1, 3000) <= 0) {
            LONG err = -1, p;
            socklen_t el = sizeof err;
            wc++;
            getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el);
            p = getpeername(s, (struct sockaddr *)&l, &len);
            printf("call %d: not writable in 3 s; connect gave %ld/%ld, SO_ERROR %ld, getpeername %ld/%ld", i, (long)rc, (long)e, (long)err, (long)p, p ? (long)Errno() : 0L);
            k = send(s, (APTR)req, sizeof req - 1, 0);
            printf(", send now %ld/%ld, select again %d\n", (long)k, k < 0 ? (long)Errno() : 0L, wait_fd(s, 1, 0));
            len = sizeof l;
            getsockname(s, (struct sockaddr *)&l, &len);
            printf("  local port %u\n", ntohs(l.sin_port));
            CloseSocket(s);
            continue;
        }
        send(s, (APTR)req, sizeof req - 1, 0);
        if (wait_fd(s, 0, 3000) <= 0) {
            LONG av = -1;
            wr++;
            IoctlSocket(s, FIONREAD, (char *)&av);
            k = recv(s, b, sizeof b, MSG_DONTWAIT);
            getsockname(s, (struct sockaddr *)&l, &len);
            printf("call %d: no answer in 3 s; port %u, FIONREAD %ld, recv now %ld/%ld\n", i, ntohs(l.sin_port), (long)av, (long)k, k < 0 ? (long)Errno() : 0L);
        } else {
            ok++;
            while (drain && wait_fd(s, 0, 3000) > 0 && recv(s, b, sizeof b, 0) > 0) ;
        }
        CloseSocket(s);
    }
    printf("%d calls: ok %d, never writable %d, no answer %d, refused at once %d, bind failed %d\n", i, ok, wc, wr, other, wrong);
    CloseLibrary(SocketBase);
    return 0;
}
