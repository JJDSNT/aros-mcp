/* fixed_entropy.c - FOR MEASUREMENT ONLY (ISSUE-0013): a deterministic "entropy" source, so that
 * handshake time and pool use can be measured on a machine without entropy.resource (the m68k
 * image). Every key exchange made with it is predictable. Linked only into programs named
 * *-measure, which say so when they start; never into anything else. */
#include <stddef.h>
#include <stdio.h>
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen)
{
    static unsigned long x = 2463534242UL;
    static int said;
    size_t i;
    (void)data;
    if (!said) { said = 1; printf("WARNING: fixed entropy, measurement build: no security at all\n"); }
    for (i = 0; i < len; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; output[i] = (unsigned char)x; }
    *olen = len;
    return 0;
}
