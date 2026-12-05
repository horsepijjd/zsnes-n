/* Shared 1.37N file handles for disk files, gzip images and archived IPS patches. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int DWORD;
extern FILE *FILEHANDLE[16];
extern unsigned char TextFile, *ZOpenFileName, *ZFileReadBlock, *ZFileWriteBlock;
extern DWORD ZOpenMode, ZCloseFileHandle, ZFileSeekHandle, ZFileSeekPos, ZFileSeekMode;
extern DWORD ZFileReadHandle, ZFileReadSize, ZFileWriteHandle, ZFileWriteSize, ZFileTellHandle;

unsigned char UseZipPatch;
extern unsigned TakeZipPatch(unsigned char **);
extern int OpenGzipROM(FILE *, unsigned char **, unsigned *);

static struct { unsigned char *data; unsigned size, pos; } images[16];

DWORD ZOpenFile(void)
{
    static const char *const modes[] = {"rb", "wb", "r+b"};
    unsigned h;
    FILE *f;
    for (h = 0; h < 16 && (FILEHANDLE[h] || images[h].data); ++h) {}
    if (h == 16 || ZOpenMode > 2) return 0xffffffff;
    if (UseZipPatch && !ZOpenMode && (images[h].size = TakeZipPatch(&images[h].data)) != 0) return h;
#if defined(ZSNES_138N) && (defined(_WIN32) || defined(__LINUX__) || defined(__DJGPP__))
    if (!ZOpenMode) {
        extern unsigned CartOpen(const char *, unsigned char **);
        images[h].size = CartOpen((const char *)ZOpenFileName, &images[h].data);
        if (images[h].size) return h;
    }
#endif
    f = fopen((const char *)ZOpenFileName, modes[ZOpenMode]);
    if (!f) return 0xffffffff;
    if (!TextFile && !ZOpenMode && OpenGzipROM(f, &images[h].data, &images[h].size) < 0) {
        fclose(f);
        return 0xffffffff;
    }
    FILEHANDLE[h] = f;
    return h;
}

DWORD ZCloseFile(void)
{
    unsigned h = ZCloseFileHandle;
    int result;
    if (h >= 16 || (!FILEHANDLE[h] && !images[h].data)) return 0xffffffff;
    result = FILEHANDLE[h] ? fclose(FILEHANDLE[h]) : 0;
    FILEHANDLE[h] = NULL;
    free(images[h].data);
    memset(&images[h], 0, sizeof(images[h]));
    return result ? 0xffffffff : 0;
}

DWORD ZFileSeek(void)
{
    unsigned h = ZFileSeekHandle;
    if (h >= 16 || (!FILEHANDLE[h] && !images[h].data) || ZFileSeekMode > 1) return 0xffffffff;
    if (images[h].data) {
        int64_t pos = (ZFileSeekMode ? (int64_t)images[h].size : 0) + (long)ZFileSeekPos;
        if (pos < 0 || pos > images[h].size) return 0xffffffff;
        images[h].pos = (unsigned)pos;
        return 0;
    }
    return fseek(FILEHANDLE[h], (long)ZFileSeekPos, ZFileSeekMode ? SEEK_END : SEEK_SET) ? 0xffffffff : 0;
}

DWORD ZFileRead(void)
{
    unsigned h = ZFileReadHandle, n = ZFileReadSize;
    if (h >= 16 || (!FILEHANDLE[h] && !images[h].data)) return 0xffffffff;
    if (images[h].data) {
        if (n > images[h].size - images[h].pos) n = images[h].size - images[h].pos;
        memcpy(ZFileReadBlock, images[h].data + images[h].pos, n);
        images[h].pos += n;
        return n;
    }
    return fread(ZFileReadBlock, 1, n, FILEHANDLE[h]);
}

DWORD ZFileWrite(void)
{
    unsigned h = ZFileWriteHandle;
    return h < 16 && FILEHANDLE[h] && fwrite(ZFileWriteBlock, 1, ZFileWriteSize, FILEHANDLE[h]) == ZFileWriteSize ? 0 : 0xffffffff;
}

DWORD ZFileTell(void)
{
    unsigned h = ZFileTellHandle;
    if (h >= 16 || (!FILEHANDLE[h] && !images[h].data)) return 0xffffffff;
    return images[h].data ? images[h].pos : (DWORD)ftell(FILEHANDLE[h]);
}
