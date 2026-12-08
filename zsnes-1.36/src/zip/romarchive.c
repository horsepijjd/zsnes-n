/* ZIP central-directory and GZIP readers for bounded in-memory ROM loading. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <zlib.h>
#ifndef _WIN32
#include <strings.h>
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#endif

#define MAX_ROM (8u * 1024 * 1024 + 32768)
#define MAX_PACKED (MAX_ROM + 65536)

static unsigned le16(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static uint32_t le32(const unsigned char *p)
{
    return le16(p) | ((uint32_t)le16(p + 2) << 16);
}

static int inflate_rom(unsigned char *data, unsigned packed, unsigned char *out, unsigned len)
{
    z_stream stream = {0};
    int result;

    /* The archive readers handle the ZIP and gzip framing and checksums. */
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return 0;
    stream.next_in = data;
    stream.avail_in = packed;
    stream.next_out = out;
    stream.avail_out = len;
    result = inflate(&stream, Z_FINISH);
    result = result == Z_STREAM_END && stream.avail_in == 0 && stream.total_out == len;
    inflateEnd(&stream);
    return result;
}

static int rom_member(const char *name)
{
    static const char *const types[] = {".sfc", ".smc", ".swc", ".fig", ".bin", ".gd3", ".gd7", ".dx2", ".ufo", ".mgd", ".048", ".058", ".078", ".usa", ".jap"};
    const char *ext = strrchr(name, '.');
    unsigned int i;
    for (i = 0; ext && i < sizeof(types)/sizeof(types[0]); ++i)
        if (!_stricmp(ext, types[i])) return 1;
    return 0;
}


static long end_directory(FILE *f)
{
    unsigned char *tail;
    long size, n, i, result = -1;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 22) return -1;
    n = size < 65557 ? size : 65557;
    tail = malloc(n);
    if (!tail) return -1;
    if (!fseek(f, -n, SEEK_END) && fread(tail, 1, n, f) == (size_t)n)
        for (i = n - 22; i >= 0; --i)
            if (le32(tail+i) == 0x06054b50 && i + 22 + le16(tail+i+20) == n) {
                result = size - n + i;
                break;
            }
    free(tail);
    return result;
}

static int read_member(FILE *f, const unsigned char *entry, unsigned char *out, unsigned capacity)
{
    unsigned char local[30], *data;
    uint32_t len = le32(entry+24), packed = le32(entry+20), at = le32(entry+42);
    unsigned method = le16(entry+10);
    int ok = 0;
    if (!len || len > capacity || packed > MAX_PACKED || at > LONG_MAX ||
        (le16(entry+8) & 1) || (method != 0 && method != 8)) return -1;
    if (fseek(f, (long)at, SEEK_SET) || fread(local, 1, 30, f) != 30 ||
        le32(local) != 0x04034b50 || le16(local+8) != method ||
        fseek(f, le16(local+26) + le16(local+28), SEEK_CUR)) return -1;
    if (method == 0) ok = packed == len && fread(out, 1, len, f) == len;
    else if ((data = malloc(packed ? packed : 1)) != NULL) {
        ok = fread(data, 1, packed, f) == packed && inflate_rom(data, packed, out, len);
        free(data);
    }
    return ok && crc32(0, out, len) == le32(entry+16) ? (int)len : -1;
}

/* Return one entry, end of directory, or an I/O error. Long names cannot
 * match a cartridge member, but still advance past their extra fields. */
static int next_entry(FILE *f, unsigned char *entry, char name[512])
{
    unsigned n;
    if (fread(entry, 1, 46, f) != 46 || le32(entry) != 0x02014b50) return 0;
    n = le16(entry + 28);
    name[0] = 0;
    if (n < 512) {
        if (fread(name, 1, n, f) != n) return 0;
        name[n] = 0;
        if (strlen(name) != n) name[0] = 0;
    } else if (fseek(f, n, SEEK_CUR)) return 0;
    return !fseek(f, le16(entry+30) + le16(entry+32), SEEK_CUR);
}

typedef struct { long directory; unsigned entries; } Directory;

static int lookup(FILE *f, const Directory *dir, const char *wanted,
                  char selected[512], unsigned char entry[46], unsigned capacity)
{
    char name[512];
    unsigned char current[46];
    unsigned i;
    int best = INT_MAX;
    uint32_t largest = 0;
    if (fseek(f, dir->directory, SEEK_SET)) return -1;
    for (i = 0; i < dir->entries; ++i) {
        const char *ext;
        uint32_t len;
        int rank;
        if (!next_entry(f, current, name)) return -1;
        if (wanted) {
            if (!_stricmp(name, wanted)) { memcpy(entry, current, 46); return 1; }
            continue;
        }
        len = le32(current+24);
        if (!name[0] || !len || len > capacity || (le16(current+8) & 1)) continue;
        ext = strrchr(name, '.');
        if (ext && (!_stricmp(ext, ".1") || !_stricmp(ext, ".a"))) rank = 0;
        else if (ext && strlen(ext)==4 && !_strnicmp(ext, ".ic", 3) && ext[3]>='1' && ext[3]<='7')
            rank = 1 + ('7'-ext[3]);
        else if (rom_member(name)) rank = 8;
        else if (len >= 32768 && (!ext || (_stricmp(ext, ".ips") && _stricmp(ext, ".txt")))) rank = 9;
        else continue;
        if (rank < best || (rank == best &&
            (len > largest || (len == largest && strcmp(name, selected) < 0)))) {
            best = rank;
            largest = len;
            strcpy(selected, name);
            memcpy(entry, current, 46);
        }
    }
    return best < INT_MAX;
}

static unsigned char *patch;
static unsigned patch_size;

unsigned TakeZipPatch(unsigned char **out)
{
    unsigned size = patch_size;
    *out = patch;
    patch = NULL;
    patch_size = 0;
    return size;
}

int LoadZipROM(const char *path, unsigned char *out, unsigned capacity)
{
    unsigned char end[22], entry[46];
    char name[512] = {0}, *ext;
    int size, more, result = -1, increment = 0;
    unsigned used = 0;
    long at;
    Directory dir;
    FILE *f = fopen(path, "rb");
    free(patch);
    patch = NULL;
    patch_size = 0;
#if defined(ZSNES_138N) && (defined(_WIN32) || defined(__LINUX__))
    if (!f) {
        extern int CartCopy(const char *, unsigned char *, unsigned);
        return CartCopy(path,out,capacity);
    }
#endif
    if (!f) return -1;
    at = end_directory(f);
    if (at < 0 || fseek(f, at, SEEK_SET) || fread(end, 1, 22, f) != 22 ||
        le32(end+4) || le16(end+8) != le16(end+10) || le32(end+16) > (unsigned long)at) goto done;
    dir.directory = (long)le32(end+16);
    dir.entries = le16(end+10);
    if (lookup(f, &dir, NULL, name, entry, capacity) != 1) goto done;
    ext = strrchr(name, '.');
    if (ext && (!_stricmp(ext, ".1") || !_stricmp(ext, ".a"))) increment = 1;
    else if (ext && strlen(ext) == 4 && !_strnicmp(ext, ".ic", 3)) increment = -1;
    for (;;) {
        size = read_member(f, entry, out+used, capacity-used);
        if (size <= 0) goto done;
        if (used && size > 512 && (size % 32768) == 512) {
            size -= 512;
            memmove(out+used, out+used+512, size);
        }
        used += size;
        if (!increment) break;
        do {
            if (increment == 1 && (ext[1] == '9' || ext[1] == 'z' || ext[1] == 'Z')) { more = 0; break; }
            if (increment == -1 && ext[3] == '1') { more = 0; break; }
            if (increment == 1) ++ext[1];
            else --ext[3];
            more = lookup(f, &dir, name, NULL, entry, capacity);
            if (more < 0) goto done;
        } while (!more && increment == -1);
        if (!more) break;
    }
    result = (int)used;
    if (!ext) ext = name + strlen(name);
    if ((size_t)(ext-name) + 5 <= sizeof(name)) {
        strcpy(ext, ".ips");
        if (lookup(f, &dir, name, NULL, entry, capacity) == 1) {
            unsigned len = le32(entry+24);
            if (len && len <= MAX_ROM && (patch = malloc(len)) != NULL) {
                if (read_member(f, entry, patch, len) == (int)len) patch_size = len;
                else { free(patch); patch = NULL; }
            }
        }
    }
done:
    fclose(f);
    return result;
}

/* Return 1 for gzip, 0 for a transparent plain file, -1 on a read error. */
int OpenGzipROM(FILE *f, unsigned char **output, unsigned *size)
{
    unsigned char header[10], footer[8], extra[2], *data = NULL, *out = NULL;
    long start, end;
    unsigned len, i, flag;
    int ok = 0;
    size_t n = fread(header, 1, sizeof(header), f);
    if (n < 2 || header[0] != 31 || header[1] != 139) return fseek(f, 0, SEEK_SET) ? -1 : 0;
    if (n != 10 || header[2] != 8 || (header[3] & 224)) return -1;
    if (header[3] & 4) {
        if (fread(extra, 1, 2, f) != 2 || fseek(f, le16(extra), SEEK_CUR)) return -1;
    }
    for (flag = 8; flag <= 16; flag <<= 1) if (header[3] & flag) {
        int c;
        do { c = fgetc(f); } while (c > 0);
        if (c == EOF) return -1;
    }
    if ((header[3] & 2) && fseek(f, 2, SEEK_CUR)) return -1;
    start = ftell(f);
    if (start < 0 || fseek(f, -8, SEEK_END) || (end = ftell(f)) <= start ||
        (unsigned long)(end-start) > MAX_PACKED || fread(footer, 1, 8, f) != 8) return -1;
    len = le32(footer + 4);
    if (!len || len > MAX_ROM) return -1;
    out = malloc(len);
    data = malloc(end-start);
    if (out && data && !fseek(f, start, SEEK_SET)) {
        i = (unsigned)(end-start);
        ok = fread(data, 1, i, f) == i && inflate_rom(data, i, out, len) && crc32(0, out, len) == le32(footer);
    }
    free(data);
    if (!ok) { free(out); return -1; }
    *output = out;
    *size = len;
    return 1;
}
