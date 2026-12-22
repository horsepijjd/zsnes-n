#ifndef ZSNES_NET_PLATFORM_H
#define ZSNES_NET_PLATFORM_H

#include <string.h>
#include <time.h>

#ifdef __LINUX__
#define NET_POSIX 1
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

typedef int SOCKET;
typedef socklen_t NetAddrLen;
typedef unsigned int NetMillis;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define closesocket close
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define NET_SEND_FLAG MSG_NOSIGNAL

static int NetStartup(void) { return 0; }
static void NetCleanup(void) {}
static int NetSocketError(void) { return errno; }
static int NetConnectPending(void) { return errno == EINPROGRESS || errno == EWOULDBLOCK; }
static int NetBlocking(SOCKET socket, int blocking)
{
    int nonblocking = !blocking;
    return ioctl(socket, FIONBIO, &nonblocking);
}
static NetMillis NetTicks(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (NetMillis)now.tv_sec * 1000u + (NetMillis)(now.tv_nsec / 1000000);
}
#elif defined(__DJGPP__)
/* Watt-32 supplies the BSD socket API through a DOS packet driver. Its
   headers must precede the DJGPP system headers on the include path. */
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <errno.h>
#include <strings.h>
#include <unistd.h>
#include <tcp.h>
#include <go32.h>
#include <sys/farptr.h>

#define NET_POSIX 1
typedef int SOCKET;
typedef int NetAddrLen;
typedef unsigned int NetMillis;
#ifndef SOCKET_ERROR
#define SOCKET_ERROR (-1)
#endif
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define NET_SEND_FLAG 0
/* Watt-32 sockets are not DJGPP file descriptors for libc select(). */
#define select select_s

#ifdef ZSNES_139N
/* Binding to the wildcard address enables Watt-32's datagram queue.
   An implicitly bound socket holds one datagram, so DTLS flights can be lost. */
static int NetBindDatagrams(SOCKET socket, int family)
{
    if (family == AF_INET) {
        struct sockaddr_in address;
        memset(&address, 0, sizeof address);
        address.sin_family = AF_INET;
        return bind(socket, (struct sockaddr *)&address, sizeof address);
    }
    return 0;
}
#endif

int NetStartup(void);
static void NetCleanup(void) {}
static int NetSocketError(void) { return errno; }
static int NetConnectPending(void) { return errno == EINPROGRESS || errno == EWOULDBLOCK; }
static int NetBlocking(SOCKET socket, int blocking)
{
    int nonblocking = !blocking;
    return ioctlsocket(socket, FIONBIO, (char *)&nonblocking);
}
/* ZSNES reprograms PIT channel 0 but still chains the BIOS tick at
   18.2 Hz, so the BIOS counter at 0040:006C stays accurate. */
static NetMillis NetTicks(void)
{
    static unsigned long last, days;
    unsigned long ticks = _farpeekl(_dos_ds, 0x46c);
    if (ticks < last) days++;  /* the BIOS counter restarts at midnight */
    last = ticks;
    return (NetMillis)((ticks + days * 0x1800b0ul) * 3600000.0 / 65543.0);
}
#else
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#if defined(_MSC_VER) && _MSC_VER <= 1200
#include <nettypes.h>
#endif
#include <windows.h>

typedef int NetAddrLen;
typedef DWORD NetMillis;
#define NET_SEND_FLAG 0

static int NetStartup(void)
{
    WSADATA data;
    WORD version = MAKEWORD(2,2);
#ifdef ZSNES_W32S
    /* Win32s and Windows NT 3.1 only have Winsock 1.1 (WSOCK32): everything ZSNES uses is in it. */
    if (WSAStartup(version, &data) == 0) {
        if (data.wVersion == version) return 0;
        WSACleanup();
    }
    version = MAKEWORD(1,1);
    if (WSAStartup(version, &data)) return -1;
    if (LOBYTE(data.wVersion) == 1 && HIBYTE(data.wVersion) >= 1) return 0;
    WSACleanup();
    return -1;
#else
    if (WSAStartup(version, &data)) return -1;
    if (data.wVersion == version) return 0;
    WSACleanup();
    return -1;
#endif
}
static void NetCleanup(void) { WSACleanup(); }
static int NetSocketError(void) { return WSAGetLastError(); }
static int NetConnectPending(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
static int NetBlocking(SOCKET socket, int blocking)
{
    u_long nonblocking = !blocking;
    return ioctlsocket(socket, FIONBIO, &nonblocking);
}
static NetMillis NetTicks(void) { return GetTickCount(); }
#endif

static void NetClose(SOCKET *socket)
{
    if (*socket != INVALID_SOCKET) closesocket(*socket);
    *socket = INVALID_SOCKET;
}

#endif
