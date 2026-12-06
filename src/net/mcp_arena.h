/* A bounded allocator over one caller's block (ISSUE-0013 T2): what mbedTLS allocates for one
 * endpoint comes from that endpoint's arena, so that endpoints cannot exhaust each other's memory
 * and everything comes back when the endpoint goes. First fit with coalescing, 16-byte aligned,
 * no system allocation, no locking (the caller locks when more than one task may use it). */
#ifndef MCP_ARENA_H
#define MCP_ARENA_H
#include <stddef.h>

typedef struct {
    unsigned char *base;
    size_t size, used, peak;        /* bytes handed out, headers included */
    unsigned long fails;            /* requests that did not fit */
    unsigned long allocs, steps;    /* requests served, free blocks visited (for measurements) */
    void *free;                     /* first free block, in address order */
} mcp_arena;

/* 0, or -1 when the block is too small for anything. */
int mcp_arena_init(mcp_arena *a, void *mem, size_t size);
void *mcp_arena_alloc(mcp_arena *a, size_t n);          /* zeroed; NULL when it does not fit */
void mcp_arena_free(mcp_arena *a, void *p);             /* p from this arena, or NULL */
/* Whether p lies inside the arena's block (inline: called on every free). */
static inline int mcp_arena_owns(const mcp_arena *a, const void *p)
{
    const unsigned char *q = (const unsigned char *)p;
    return a->base && q > a->base && q < a->base + a->size;
}
#endif
