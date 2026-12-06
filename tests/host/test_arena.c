/* test_arena - mcp_arena against a model: random allocations and frees, contents checked for
 * overlap, all memory back at the end, double frees and stray pointers ignored. */
#include "../../src/net/mcp_arena.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { int c_ = !!(c); checks++; if (!c_) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    static unsigned char mem[200000];
    static struct { unsigned char *p; size_t n; unsigned char v; } live[512];
    mcp_arena a;
    int i, round, nlive = 0;
    unsigned seed = 12345;
    CHECK(mcp_arena_init(&a, mem + 3, sizeof mem - 3) == 0, "init");
    for (round = 0; round < 200000; round++) {
        seed = seed * 1103515245u + 12345u;
        if (nlive < 512 && (seed >> 16) % 3) {
            size_t n = 1 + (seed >> 8) % ((seed & 1) ? 64 : 9000);
            unsigned char *p = mcp_arena_alloc(&a, n);
            if (p) {
                size_t k;
                for (k = 0; k < n; k++) if (p[k]) break;
                CHECK(k == n, "not zeroed");
                CHECK(((size_t)p & 15) == 0, "alignment");
                live[nlive].p = p; live[nlive].n = n; live[nlive].v = (unsigned char)round;
                memset(p, live[nlive].v, n);
                nlive++;
            }
        } else if (nlive) {
            int k = (int)((seed >> 4) % (unsigned)nlive);
            size_t j;
            for (j = 0; j < live[k].n; j++) if (live[k].p[j] != live[k].v) break;
            CHECK(j == live[k].n, "a block was overwritten");
            mcp_arena_free(&a, live[k].p);
            if (round % 97 == 0) mcp_arena_free(&a, live[k].p);           /* double free: ignored */
            if (round % 89 == 0) mcp_arena_free(&a, live[k].p + 16);      /* stray pointer: ignored */
            live[k] = live[--nlive];
        }
    }
    for (i = 0; i < nlive; i++) mcp_arena_free(&a, live[i].p);
    CHECK(a.used == 0, "used %lu at the end", (unsigned long)a.used);
    CHECK(mcp_arena_alloc(&a, a.size - 64) != NULL, "everything merged back into one block");
    CHECK(mcp_arena_alloc(&a, 1) == NULL || a.used <= a.size, "bounded");
    CHECK(mcp_arena_owns(&a, mem + 100) && !mcp_arena_owns(&a, mem + sizeof mem + 16), "owns");
    printf("arena: %d checks, peak %lu of %lu, %lu refused, %d failures\n", checks, (unsigned long)a.peak,
           (unsigned long)a.size, a.fails, fails);
    return fails != 0;
}
