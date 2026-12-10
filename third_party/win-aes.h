#ifndef ZSNES_WIN_AES_H
#define ZSNES_WIN_AES_H

#include <windows.h>
#include <wolfssl/wolfcrypt/cpuid.h>
#include <malloc.h>
#include <wolfssl/wolfcrypt/memory.h>

static void *WolfAesMalloc(size_t size)
{
    return _aligned_malloc(size, 16);
}

static void *WolfAesRealloc(void *ptr, size_t size)
{
    return _aligned_realloc(ptr, size, 16);
}

static int WolfAesOsSupported(void)
{
    typedef BOOL (WINAPI *ProcessorFeatureQuery)(DWORD);
    ProcessorFeatureQuery has_feature = (ProcessorFeatureQuery)
        GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "IsProcessorFeaturePresent");
    return has_feature && has_feature(PF_XMMI64_INSTRUCTIONS_AVAILABLE);
}

static int ConfigureWolfAes(void)
{
    if (!WolfAesOsSupported()) cpuid_select_flags(0);
    /* The i386 assembly requires a 16-byte-aligned expanded AES key. */
    return wolfSSL_SetAllocators(WolfAesMalloc, _aligned_free, WolfAesRealloc);
}

#endif
