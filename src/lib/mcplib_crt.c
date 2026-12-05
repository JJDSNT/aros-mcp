/* The few C functions the core and the compiler call, inside mcp.library, which links no
 * C library: no stdc.library to open, no per-task C state, nothing to set up at open.
 * memcpy is exec's CopyMem(); the rest are plain loops. Built with
 * -fno-tree-loop-distribute-patterns so that the compiler does not turn them back into
 * calls to themselves. */
#include <exec/types.h>
#include <proto/exec.h>
#include <string.h>

void *memcpy(void *d, const void *s, size_t n) { if (n) CopyMem((APTR)s, d, n); return d; }

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d;
    const unsigned char *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else if (a > b) while (n--) a[n] = b[n];
    return d;
}

void *memset(void *d, int c, size_t n) { unsigned char *a = d; while (n--) *a++ = (unsigned char)c; return d; }

int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = x, *b = y;
    for (; n; n--, a++, b++) if (*a != *b) return *a - *b;
    return 0;
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *a = s;
    for (; n; n--, a++) if (*a == (unsigned char)c) return (void *)a;
    return NULL;
}

size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }

char *strchr(const char *s, int c)
{
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; }
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
