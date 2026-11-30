/* memhog KB [SECONDS] - takes memory until about KB are left, and holds it. */
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
struct node { struct node *next; ULONG size; };
int main(int argc, char **argv)
{
    struct node *l = NULL, *n;
    ULONG keep = (argc > 1 ? atoi(argv[1]) : 512) * 1024, size = 64 << 20;
    int i, secs = argc > 2 ? atoi(argv[2]) : 30;
    while (size >= 4096) {
        if (AvailMem(MEMF_ANY) > keep + size && (n = AllocMem(size, MEMF_ANY)) != NULL) { n->next = l; n->size = size; l = n; }
        else size >>= 1;
    }
    printf("left %lu KB, largest %lu KB\n", (unsigned long)(AvailMem(MEMF_ANY) >> 10), (unsigned long)(AvailMem(MEMF_LARGEST) >> 10));
    fflush(stdout);
    for (i = 0; i < secs * 5 && !(CheckSignal(SIGBREAKF_CTRL_C)); i++) Delay(10);
    printf("before giving back %lu KB\n", (unsigned long)(AvailMem(MEMF_ANY) >> 10));
    while ((n = l) != NULL) { l = n->next; FreeMem(n, n->size); }
    return 0;
}
