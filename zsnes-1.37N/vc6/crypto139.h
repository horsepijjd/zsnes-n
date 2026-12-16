/* Windows SDK declarations that the 1.39N crypto sources use and the VC6
   headers lack or spell differently. The VC6 1.39N build includes this first
   in each translation unit that uses wolfSSL. */
#ifndef ZSNES_VC6_CRYPTO139_H
#define ZSNES_VC6_CRYPTO139_H
#include "../../third_party/vc6-wolfssl.h"
/* The VC6 wincrypt.h declares CryptoAPI only for _WIN32_WINNT 0x0400. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0400
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#define in6_addr in_addr6
#ifndef CRYPT_SILENT
#define CRYPT_SILENT 0x40
#endif
typedef HCRYPTPROV HCRYPTPROV_LEGACY;
/* A C99 snprintf over _vsnprintf, which does not terminate a truncated string. */
#include <stdarg.h>
#include <stdio.h>
static int zsnes_vc6_snprintf(char *buffer, size_t size, const char *format, ...)
{
    va_list arguments;
    int result;
    if (!size) return -1;
    va_start(arguments, format);
    result = _vsnprintf(buffer, size, format, arguments);
    va_end(arguments);
    buffer[size - 1] = 0;
    return result;
}
#define snprintf zsnes_vc6_snprintf
#endif
