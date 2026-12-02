#ifndef ZSNES_NET_PLATFORM_H
#define ZSNES_NET_PLATFORM_H

#include <string.h>
#include <time.h>

#ifdef __LINUX__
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
    if (WSAStartup(version, &data)) return -1;
    if (data.wVersion == version) return 0;
    WSACleanup();
    return -1;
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
