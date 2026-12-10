#include <stdio.h>
#include "win/winrng.c"

static int unavailable(unsigned char *out, unsigned int size)
{
    memset(out, 0xff, size);
    return 0;
}

int main(void)
{
    unsigned char first[32], second[32], zeros[32] = {0};
    if (wolfSSL_Init() != WOLFSSL_SUCCESS) return 1;
    if (WinNetRandomSeed(first, sizeof first) || !memcmp(first, zeros, sizeof first)) return 2;
    if (seed_from(first, sizeof first, unavailable, unavailable, timing_seed) ||
        seed_from(second, sizeof second, unavailable, unavailable, timing_seed) ||
        !memcmp(first, second, sizeof first)) {
        fputs("Windows timing source did not pass its health tests\n", stderr);
        return 3;
    }
    if (!seed_from(first, sizeof first, unavailable, unavailable, unavailable) ||
        memcmp(first, zeros, sizeof first)) return 4;
    puts("PASS Windows seed, forced fallback to timing, and zeroing on source failure");
    wolfSSL_Cleanup();
    return 0;
}
