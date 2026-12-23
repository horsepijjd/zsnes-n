#include "win/netplat.h"
#include <stdio.h>
#include <stdlib.h>
#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include "dos/netca.h"
#include "dos/netrng.h"

int NetStartup(void)
{
    static int started, result;
    if (!started) {
        started = 1;
        result = sock_init();
    }
    return result;
}

int NetCryptoConfigPath(char *out, size_t size, const char *name)
{
    if (strlen(name) >= size) return 0;
    strcpy(out, name);
    return 1;
}

static int check_input(void)
{
    unsigned char keys[DOS_ENTROPY_KEYS] = {0};
    if (!DOSNetEntropyPrepare(1)) return 0;
    if (DOSNetEntropyPoll(0, 0, 0, keys)) return 0;
    if (!DOSNetEntropyPoll(1, 0, 0, keys) || !DOSNetEntropyPoll(1, 0, 1, keys)) return 0;
    if (DOSNetEntropyPoll(1, 0, 1, keys)) return 0;
    keys[30] = 1;
    if (!DOSNetEntropyPoll(1, 0, 1, keys)) return 0;
    keys[159] = 1;
    if (!DOSNetEntropyPoll(1, 0, 1, keys)) return 0;
    keys[159] = 0;
    return DOSNetEntropyPoll(1, 0, 1, keys);
}

int main(int argc, char **argv)
{
    int ok = 0;
    if (argc == 2 && !strcmp(argv[1], "input")) {
        ok = check_input();
    } else if (argc == 2 && !strcmp(argv[1], "rng")) {
        unsigned char first[32], next[32];
        ok = DOSNetEntropyPrepare(0) && !DOSNetRandomSeed(first, sizeof first) &&
             !DOSNetRandomSeed(next, sizeof next) && memcmp(first, next, sizeof first);
        printf("SOURCE=%s\n", DOSNetEntropyStatus());
    } else if (wolfSSL_Init() == WOLFSSL_SUCCESS) {
        if (argc == 2 && !strcmp(argv[1], "trust")) {
            WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfTLSv1_3_client_method());
            ok = ctx && NetCATrust(ctx);
            printf("SOURCE=%s\n", NetCASource(0));
            if (ctx) wolfSSL_CTX_free(ctx);
        } else if (argc == 4 && !strcmp(argv[1], "update") && !NetStartup()) {
            NetCAUpdate(atoi(argv[2]), atoi(argv[3]), 0);
            printf("STATUS=%s\n", NetCAStatus());
            ok = 1;
        }
        wolfSSL_Cleanup();
    }
    puts(ok ? "RESULT=PASS" : "RESULT=FAIL");
    return !ok;
}
