#include "zpng.h"

#ifndef NO_PNG
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#ifdef __WIN32__
#include <windows.h>
#endif

extern unsigned char *vidbuffer;
extern unsigned char cbitmode;
extern unsigned short resolutn;
extern unsigned int vesa2_rpos, vesa2_gpos, vesa2_bpos;
#ifndef __MSDOS__
extern char fnames[512];
#endif

enum { width = 256, stride = 288, row_size = 1 + width * 3 };

static void put_be32(unsigned char *out, unsigned long value)
{
    out[0] = (unsigned char)(value >> 24);
    out[1] = (unsigned char)(value >> 16);
    out[2] = (unsigned char)(value >> 8);
    out[3] = (unsigned char)value;
}

static int write_chunk(FILE *file, const char *type, const unsigned char *data, unsigned size)
{
    unsigned char header[8], checksum[4];
    unsigned long crc = crc32(0, (const unsigned char *)type, 4);
    put_be32(header, size);
    memcpy(header + 4, type, 4);
    if (size) crc = crc32(crc, data, size);
    put_be32(checksum, crc);
    return fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
           (!size || fwrite(data, 1, size, file) == size) &&
           fwrite(checksum, 1, sizeof(checksum), file) == sizeof(checksum);
}

static void write_png(const char *name, const unsigned char *rows, unsigned height)
{
    static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char ihdr[13] = {0, 0, 0, 0, 0, 0, 0, 0, 8, 2, 0, 0, 0};
    unsigned long input_size = row_size * height, size = compressBound(input_size);
    unsigned char *data = malloc(size);
    FILE *file;
    int ok = 0;

    if (!data) return;
    if (compress2(data, &size, rows, input_size, Z_BEST_COMPRESSION) == Z_OK &&
        (file = fopen(name, "wb")) != NULL) {
        put_be32(ihdr, width);
        put_be32(ihdr + 4, height);
        ok = fwrite(signature, 1, sizeof(signature), file) == sizeof(signature) &&
             write_chunk(file, "IHDR", ihdr, sizeof(ihdr)) &&
             write_chunk(file, "IDAT", data, (unsigned)size) &&
             write_chunk(file, "IEND", NULL, 0);
        if (fclose(file)) ok = 0;
        if (!ok) remove(name);
    }
    free(data);
}

static int screenshot_name(char name[544])
{
    char *suffix = name;
#ifdef __WIN32__
    SYSTEMTIME time;
#else
    struct stat info;
    unsigned i;
#endif

#ifndef __MSDOS__
    const char *base = fnames + 1;
    const char *p;
    for (p = base; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    p = strrchr(base, '.');
    if (p == NULL || p == base) p = base + strlen(base);
    while (base < p) {
        *suffix++ = *base == ' ' ? '_' : *base;
        ++base;
    }
    if (suffix == name) {
        memcpy(name, "Image", 5);
        suffix += 5;
    }
#endif

#ifdef __WIN32__
    GetLocalTime(&time);
    sprintf(suffix, " %04u %02u_%02u %02u-%02u-%02u.png", (unsigned)time.wYear,
            (unsigned)time.wMonth, (unsigned)time.wDay, (unsigned)time.wHour,
            (unsigned)time.wMinute, (unsigned)time.wSecond);
    return 1;
#else
    for (i = 0; i < 10000; ++i) {
#ifdef __MSDOS__
        sprintf(suffix, i < 1000 ? "Image%03u.png" : "Imag%04u.png", i);
#else
        sprintf(suffix, "_%04u.png", i);
#endif
        if (stat(name, &info) != 0) return 1;
    }
    return 0;
#endif
}

void Grab_PNG_Data(void)
{
    char name[544];
    unsigned y, x, height = resolutn == 239 ? 239 : 224;
    unsigned char *rows, *row;

    if (!screenshot_name(name)) return;
    rows = malloc(row_size * height);
    if (!rows) return;
    row = rows;
    for (y = 0; y < height; ++y) {
        unsigned offset = (y + 1) * stride + 16;
        *row++ = 0;
        if (cbitmode == 1) {
            const unsigned short *pixels = (const unsigned short *)vidbuffer + offset;
            for (x = 0; x < width; ++x) {
                unsigned pixel = pixels[x];
                *row++ = (unsigned char)(((pixel >> vesa2_rpos) & 31) << 3);
                *row++ = (unsigned char)(((pixel >> vesa2_gpos) & 31) << 3);
                *row++ = (unsigned char)(((pixel >> vesa2_bpos) & 31) << 3);
            }
        } else {
            const unsigned char *pixels = vidbuffer + offset;
            const unsigned char *palette = vidbuffer + 100001;
            for (x = 0; x < width; ++x) {
                memcpy(row, palette + pixels[x] * 3, 3);
                row += 3;
            }
        }
    }
    write_png(name, rows, height);
    free(rows);
}
#endif
