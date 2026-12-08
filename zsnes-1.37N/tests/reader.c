/* Small driver for the archive reader and screenshot writer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "../../zsnes-1.36/src/zip/zpng.h"

int LoadZipROM(const char *, unsigned char *, unsigned);
int OpenGzipROM(FILE *, unsigned char **, unsigned *);
unsigned TakeZipPatch(unsigned char **);

static unsigned short frame[288 * 240];
unsigned char *vidbuffer = (unsigned char *)frame;
unsigned char cbitmode;
unsigned short resolutn;
unsigned int vesa2_rpos = 11, vesa2_gpos = 6, vesa2_bpos = 0;
char fnames[512] = "\0cart.demo.sfc";

static void screenshot(int full_color)
{
    cbitmode = (unsigned char)full_color;
    resolutn = full_color ? 239 : 224;
    if (full_color) {
        frame[288 + 16] = 0xf800;
        frame[239 * 288 + 16 + 255] = 0x001f;
    } else {
        vidbuffer[100001 + 3] = 19;
        vidbuffer[100001 + 4] = 120;
        vidbuffer[100001 + 5] = 250;
        vidbuffer[288 + 16] = 1;
        vidbuffer[224 * 288 + 16 + 255] = 1;
    }
    Grab_PNG_Data();
}

int main(int argc, char **argv)
{
    unsigned capacity = 6 * 1024 * 1024 + 32768, size = 0;
    unsigned char *bytes = NULL;
    FILE *f;
    int n;
    if (strcmp(zlibVersion(), "1.4")) return 2;
    if (argc == 2 && (!strcmp(argv[1], "rgb") || !strcmp(argv[1], "indexed"))) {
        screenshot(!strcmp(argv[1], "rgb"));
        return 0;
    }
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
