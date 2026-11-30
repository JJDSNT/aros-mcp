/* Is entropy.resource there, and does it give bytes? */
#include <exec/types.h>
#include <resources/entropy.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/entropy.h>
#include <stdio.h>
int main(void)
{
    struct Library *EntropyBase = OpenResource(ENTROPYNAME);
    UBYTE b[32];
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("%s: %s\n", (char *)ENTROPYNAME, EntropyBase ? "present" : "ABSENT");
    for (i = 0; EntropyBase && i < 3; i++) {
        LONG n = GetEntropy(b, sizeof b);
        printf("GetEntropy(32) = %ld, first bytes %02x%02x%02x%02x\n", (long)n, b[0], b[1], b[2], b[3]);
    }
    return 0;
}
