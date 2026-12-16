/* inet_pton for the VC6 build of wolfSSL. InetPtonA needs Windows Vista,
   so parse IPv4 here and pass IPv6 to WSAStringToAddressA, which Winsock 2
   provides on Windows 95 and later. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string.h>

static int parse_ipv4(const char *src, unsigned char *dst)
{
    int part;
    for (part = 0; part < 4; ++part) {
        unsigned value = 0;
        int digits = 0;
        while (*src >= '0' && *src <= '9') {
            /* Reject leading zeros, as inet_pton does. */
            if (digits && value == 0) return 0;
            value = value * 10 + (unsigned)(*src++ - '0');
            if (++digits > 3 || value > 255) return 0;
        }
        if (!digits) return 0;
        dst[part] = (unsigned char)value;
        if (part < 3 && *src++ != '.') return 0;
    }
    return *src == 0;
}

int ZsnesVC6InetPton(int family, const char *src, void *dst)
{
    if (family == AF_INET) {
        unsigned char address[4];
        if (!parse_ipv4(src, address)) return 0;
        memcpy(dst, address, sizeof address);
        return 1;
    }
    if (family == AF_INET6) {
        struct sockaddr_in6 address;
        char text[64];
        int length = sizeof address;
        size_t size = strlen(src);
        /* Accept only a bare address, without a port, brackets, or scope. */
        if (!size || size >= sizeof text || strpbrk(src, "[]%") ||
            strspn(src, "0123456789abcdefABCDEF:.") != size || !strchr(src, ':'))
            return 0;
        memcpy(text, src, size + 1);
        memset(&address, 0, sizeof address);
        if (WSAStringToAddressA(text, AF_INET6, NULL, (struct sockaddr *)&address, &length) != 0 ||
            address.sin6_family != AF_INET6)
            return 0;
        memcpy(dst, &address.sin6_addr, 16);
        return 1;
    }
    WSASetLastError(WSAEAFNOSUPPORT);
    return -1;
}
