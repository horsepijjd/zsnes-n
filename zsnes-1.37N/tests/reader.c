/* Small x86 driver used by test-archives.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LoadZipROM(const char *, unsigned char *, unsigned);
int OpenGzipROM(FILE *, unsigned char **, unsigned *);
unsigned TakeZipPatch(unsigned char **);

int main(int argc, char **argv)
{
    unsigned capacity = 6 * 1024 * 1024 + 32768, size = 0;
    unsigned char *bytes = NULL;
    FILE *f;
    int n;
    if (argc != 4) return 2;
    if (!strcmp(argv[1], "gzip")) {
        f = fopen(argv[2], "rb");
        if (!f) return 2;
        n = OpenGzipROM(f, &bytes, &size);
        fclose(f);
        if (n != 1) return 1;
    } else {
        bytes = malloc(capacity);
        if (!bytes) return 2;
        n = LoadZipROM(argv[2], bytes, capacity);
        if (n < 0) { free(bytes); return 1; }
        size = n;
        if (!strcmp(argv[1], "ips")) { free(bytes); size = TakeZipPatch(&bytes); }
    }
    f = fopen(argv[3], "wb");
    if (!f) return 2;
    n = size && fwrite(bytes, 1, size, f) == size;
    free(bytes);
    return fclose(f) || !n;
}
