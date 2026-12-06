#include "mcp_arena.h"
#include <string.h>

/* Every block, free or not, begins with its size (header included) and a magic word; a free one
 * also links to the next free block. The free list is kept in address order so that a freed block
 * merges with both neighbours. */
typedef struct blk {
    size_t size;
    size_t magic;                   /* USED or FREE: catches double frees and stray pointers */
    struct blk *next;               /* free blocks only */
    size_t pad;                     /* the header stays 16-byte aligned on 32 and 64 bits */
} blk;

#define USED ((size_t)0x55534544u)
#define FREE ((size_t)0x46524545u)
#define HDR (((sizeof(blk) + 15) / 16) * 16)
#define MIN (HDR + 16)

int mcp_arena_init(mcp_arena *a, void *mem, size_t size)
{
    unsigned char *p = mem;
    size_t skip = (16 - ((size_t)p & 15)) & 15;
    blk *b;
    memset(a, 0, sizeof *a);
    if (size < skip + MIN) return -1;
    p += skip;
    size = (size - skip) & ~(size_t)15;
    b = (blk *)p;
    b->size = size;
    b->magic = FREE;
    b->next = NULL;
    a->base = p;
    a->size = size;
    a->free = b;
    return 0;
}

int mcp_arena_owns(const mcp_arena *a, const void *p)
{
    const unsigned char *q = p;
    return a->base && q >= a->base + HDR && q < a->base + a->size;
}

void *mcp_arena_alloc(mcp_arena *a, size_t n)
{
    blk **pp, *b;
    size_t need;
    if (n > a->size) { a->fails++; return NULL; }
    need = HDR + ((n + 15) & ~(size_t)15);
    if (need < MIN) need = MIN;
    a->allocs++;
    for (pp = (blk **)&a->free; (b = *pp) != NULL; pp = &b->next) {
        a->steps++;
        if (b->size < need) continue;
        if (b->size - need >= MIN) {                /* split: the tail stays free */
            blk *t = (blk *)((unsigned char *)b + need);
            t->size = b->size - need;
            t->magic = FREE;
            t->next = b->next;
            *pp = t;
            b->size = need;
        } else
            *pp = b->next;
        b->magic = USED;
        b->next = NULL;
        a->used += b->size;
        if (a->used > a->peak) a->peak = a->used;
        memset((unsigned char *)b + HDR, 0, b->size - HDR);
        return (unsigned char *)b + HDR;
    }
    a->fails++;
    return NULL;
}

void mcp_arena_free(mcp_arena *a, void *p)
{
    blk *b, *prev = NULL, *cur;
    if (!p || !mcp_arena_owns(a, p)) return;
    b = (blk *)((unsigned char *)p - HDR);
    if (b->magic != USED) return;                   /* not a live block: ignored, never corrupts */
    a->used -= b->size;
    b->magic = FREE;
    for (cur = a->free; cur && cur < b; cur = cur->next) { prev = cur; a->steps++; }
    b->next = cur;
    if (prev) prev->next = b;
    else a->free = b;
    if (cur && (unsigned char *)b + b->size == (unsigned char *)cur) {     /* merge with the next */
        b->size += cur->size;
        b->next = cur->next;
        cur->magic = 0;
    }
    if (prev && (unsigned char *)prev + prev->size == (unsigned char *)b) {  /* and the previous */
        prev->size += b->size;
        prev->next = b->next;
        b->magic = 0;
    }
}
