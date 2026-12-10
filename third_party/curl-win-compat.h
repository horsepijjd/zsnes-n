#ifndef ZSNES_CURL_WIN_COMPAT_H
#define ZSNES_CURL_WIN_COMPAT_H

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <string.h>

/* curl only uses the exclusive lock for short global init/cleanup sections. */
static __inline void curl_lock(SRWLOCK *lock)
{
    while (InterlockedCompareExchangePointer(&lock->Ptr, lock, NULL) != NULL)
        Sleep(1);
}

static __inline void curl_unlock(SRWLOCK *lock)
{
    InterlockedExchangePointer(&lock->Ptr, NULL);
}

static __inline unsigned int curl_interface_index(const char *name)
{
    typedef unsigned int (WINAPI *InterfaceIndex)(const char *);
    static const char suffix[] = "\\iphlpapi.dll";
    char path[MAX_PATH];
    UINT length = GetSystemDirectoryA(path, sizeof path);
    HMODULE dll;
    InterfaceIndex index;
    unsigned int result;
    if (!length || length >= sizeof path || sizeof suffix > sizeof path - length) return 0;
    memcpy(path + length, suffix, sizeof suffix);
    dll = LoadLibraryA(path);
    if (!dll) return 0;
    index = (InterfaceIndex)GetProcAddress(dll, "if_nametoindex");
    result = index ? index(name) : 0;
    FreeLibrary(dll);
    return result;
}

#define AcquireSRWLockExclusive curl_lock
#define ReleaseSRWLockExclusive curl_unlock
#define InitializeCriticalSectionEx(section, spin, flags) InitializeCriticalSectionAndSpinCount(section, spin)
#define if_nametoindex curl_interface_index
#endif
