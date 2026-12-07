/* mcp_secopt's pure part (ISSUE-0010): the address and the plaintext policy. */
#include "../../src/app/mcp_secopt.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
    unsigned long a = 0;
    char t[64];
    CHECK(mcp_secopt_addr("127.0.0.1", &a) == 0 && a == 0x7f000001UL);
    CHECK(mcp_secopt_addr("0.0.0.0", &a) == 0 && a == 0);
    CHECK(mcp_secopt_addr("192.168.166.2", &a) == 0 && a == 0xc0a8a602UL);
    CHECK(mcp_secopt_addr("256.0.0.1", &a) == -1);
    CHECK(mcp_secopt_addr("1.2.3", &a) == -1);
    CHECK(mcp_secopt_addr("1.2.3.4x", &a) == -1);
    CHECK(mcp_secopt_addr("", &a) == -1);
    CHECK(mcp_secopt_addr(NULL, &a) == -1);
    /* loopback: plaintext allowed, with or without the lab option */
    CHECK(mcp_secopt_policy(0x7f000001UL, 0, 0) == NULL);
    CHECK(mcp_secopt_policy(0x7f0000feUL, 0, 0) == NULL);   /* 127.0.0.0/8 */
    /* off loopback: TLS, or the lab option; LISTEN alone is not enough */
    CHECK(mcp_secopt_policy(0, 0, 0) != NULL);               /* 0.0.0.0: every interface */
    CHECK(mcp_secopt_policy(0xc0a8a602UL, 0, 0) != NULL);
    CHECK(mcp_secopt_policy(0x80000001UL, 0, 0) != NULL);    /* 128.0.0.1 is not loopback */
    CHECK(mcp_secopt_policy(0, 1, 0) == NULL);
    CHECK(mcp_secopt_policy(0, 0, 1) == NULL);
    CHECK(strstr(mcp_secopt_policy(0, 0, 0), "LABPLAIN") != NULL);
    /* the token file's line */
    strcpy(t, "abcdefghijklmnop \t\r\nsecond");
    CHECK(mcp_secopt_token_line(t) == 16 && !strcmp(t, "abcdefghijklmnop"));
    strcpy(t, "\n");
    CHECK(mcp_secopt_token_line(t) == 0);
    printf("test_secopt: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
