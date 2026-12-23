/* IPX and modem (serial) netplay for the Win32s build, behind the interfaces of the DOS port:
   - IPX: the functions and buffers zsnes-1.36/src/dos/zsipx.asm calls (in DOS a real-mode IPX
     driver, here Winsock's AF_IPX datagram sockets: NWLink on Windows NT, the IPX/SPX-compatible
     protocol on Windows 95, a NetWare IPX Winsock where one is installed on Windows 3.1). The
     packets go to the broadcast address on socket 0x869C, the DOS client's socket.
   - Modem / null modem: the Win32 communications API on COM1-COM4 (Win32s passes it to the
     16-bit COMM driver). dos/modemapi.asm gives the routines the register interface of
     dos/modemrtn.asm and calls these functions; received bytes go into the same ring buffer
     (modembuffer/modemhead/modemtail) the DOS interrupt handler fills.
   Everything runs from the emulator's thread: reads never block. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock.h>
#include <wsipx.h>
#include <string.h>
#include "w32srt.h"

/* ---- IPX ---- */
#define IPX_SOCKET 0x869C
#define IPX_PACKET 576
unsigned short ipx_initcode = 1;
unsigned char ipx_packet[IPX_PACKET];
unsigned int ipx_packet_size;
unsigned char ipx_packet_ready;
unsigned char ipx_read_packet[IPX_PACKET];

static SOCKET ipxSocket = INVALID_SOCKET;
static unsigned char ipxPending[IPX_PACKET];
static int ipxPendingSize = -1;
static int ipxStarted;
static int ipxSends, ipxReceives;
static SOCKADDR_IPX ipxLocal;

/* The reason IPX did not start, shown below UNABLE TO INIT IPX in the IPX window (guinetpl.inc). */
char NetIPXError[64];

void ipx_init(void)
{
    WSADATA data;
    SOCKADDR_IPX addr;
    int len, yes = 1;
    u_long nonblocking = 1;
    ipx_initcode = 1;
    NetIPXError[0] = 0;
    if (!ipxStarted) {
        if (WSAStartup(MAKEWORD(1, 1), &data)) { strcpy(NetIPXError, "NO WINSOCK\r\n"); W32sTrace("ipx: WSAStartup failed"); return; }
        ipxStarted = 1;
    }
    ipxSocket = socket(AF_IPX, SOCK_DGRAM, NSPROTO_IPX);
    if (ipxSocket == INVALID_SOCKET) {
        int e = WSAGetLastError();
        wsprintfA(NetIPXError, "NO IPX PROTOCOL (WINSOCK %d)\r\n", e);
        W32sTrace("ipx: socket(AF_IPX) failed with %d: no IPX protocol for Winsock", e);
        return;
    }
    setsockopt(ipxSocket, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof(yes));
    memset(&addr, 0, sizeof(addr));
    addr.sa_family = AF_IPX;
    addr.sa_socket = htons(IPX_SOCKET);
    if (bind(ipxSocket, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        int e = WSAGetLastError();
        wsprintfA(NetIPXError, "IPX BIND FAILED (%d)\r\n", e);
        W32sTrace("ipx: bind to socket %04X failed with %d", IPX_SOCKET, e);
        closesocket(ipxSocket);
        ipxSocket = INVALID_SOCKET;
        return;
    }
    ioctlsocket(ipxSocket, FIONBIO, &nonblocking);
    len = sizeof(ipxLocal);
    memset(&ipxLocal, 0, sizeof(ipxLocal));
    getsockname(ipxSocket, (struct sockaddr *)&ipxLocal, &len);
    W32sTrace("ipx: socket %04X open, network %02X%02X%02X%02X node %02X%02X%02X%02X%02X%02X", IPX_SOCKET,
              (BYTE)ipxLocal.sa_netnum[0], (BYTE)ipxLocal.sa_netnum[1], (BYTE)ipxLocal.sa_netnum[2], (BYTE)ipxLocal.sa_netnum[3],
              (BYTE)ipxLocal.sa_nodenum[0], (BYTE)ipxLocal.sa_nodenum[1], (BYTE)ipxLocal.sa_nodenum[2],
              (BYTE)ipxLocal.sa_nodenum[3], (BYTE)ipxLocal.sa_nodenum[4], (BYTE)ipxLocal.sa_nodenum[5]);
    ipxPendingSize = -1;
    ipx_initcode = 0;
}

/* The local ID the IPX window shows and the connection protocol compares (the DOS client uses
   the BIOS timer count). */
unsigned short NetIPXLocalId(void)
{
    return (unsigned short)(GetTickCount() ^ (GetCurrentProcessId() * 40503u));
}

void ipx_deinit(void)
{
    if (ipxSocket != INVALID_SOCKET) closesocket(ipxSocket);
    ipxSocket = INVALID_SOCKET;
    W32sTrace("ipx: closed after %d packets sent, %d received", ipxSends, ipxReceives);
}

void sendpacket(void)
{
    SOCKADDR_IPX to;
    unsigned int size = ipx_packet_size;
    if (ipxSocket == INVALID_SOCKET) return;
    if (size > IPX_PACKET) size = IPX_PACKET;
    memset(&to, 0, sizeof(to));
    to.sa_family = AF_IPX;
    memcpy(to.sa_netnum, ipxLocal.sa_netnum, 4);       /* this network; 0 if it is not known */
    memset(to.sa_nodenum, 0xFF, 6);                     /* broadcast, as the DOS client does */
    to.sa_socket = htons(IPX_SOCKET);
    if (sendto(ipxSocket, (const char *)ipx_packet, (int)size, 0, (struct sockaddr *)&to, sizeof(to)) == SOCKET_ERROR) {
        static int traced;
        if (traced++ < 5) W32sTrace("ipx: sendto failed with %d", WSAGetLastError());
    } else ++ipxSends;
}

/* Packets this computer broadcast come back to it: they are dropped here, the protocol above
   also checks the sender's ID. */
static int FromHere(const SOCKADDR_IPX *from)
{
    return !memcmp(from->sa_nodenum, ipxLocal.sa_nodenum, 6) && !memcmp(from->sa_netnum, ipxLocal.sa_netnum, 4);
}

void checkpacket(void)
{
    ipx_packet_ready = 0;
    if (ipxSocket == INVALID_SOCKET) return;
    while (ipxPendingSize < 0) {
        SOCKADDR_IPX from;
        int len = sizeof(from);
        int n = recvfrom(ipxSocket, (char *)ipxPending, sizeof(ipxPending), 0, (struct sockaddr *)&from, &len);
        if (n == SOCKET_ERROR) return;
        if (FromHere(&from)) continue;
        ipxPendingSize = n;
        ++ipxReceives;
    }
    ipx_packet_ready = 1;
}

void read_packet(void)
{
    if (ipxPendingSize < 0) return;
    memset(ipx_read_packet, 0, sizeof(ipx_read_packet));
    memcpy(ipx_read_packet, ipxPending, ipxPendingSize);
    ipxPendingSize = -1;
}

/* ---- serial port ---- */
extern unsigned char modembuffer[2048];
extern unsigned int modemhead, modemtail;
extern unsigned char ComNum;
extern unsigned int BaudRate;

static HANDLE com = INVALID_HANDLE_VALUE;
static DWORD comBytesIn, comBytesOut;

/* BaudRate is the index of the DOS UART divisor table (modemrtn.asm BRateSel). */
static const DWORD baudRates[] = { 9600, 14400, 19200, 28800, 38400, 57600, 115200 };

/* Returns 0 when the port is open. */
int NetComOpen(void)
{
    char name[8];
    DCB dcb;
    COMMTIMEOUTS t;
    unsigned port = ComNum >= 1 && ComNum <= 4 ? ComNum : 2;
    DWORD baud;
    char ini[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, ini, MAX_PATH);
    while (n && ini[n - 1] != '.') --n;
    if (n) { lstrcpyA(ini + n, "INI"); }
    /* [Win32s] ComPort=1..9 overrides the port chosen in the GUI (for tests and ports above COM4). */
    n = GetPrivateProfileIntA("Win32s", "ComPort", 0, ini);
    if (n >= 1 && n <= 9) port = n;
    baud = BaudRate < sizeof(baudRates) / sizeof(baudRates[0]) ? baudRates[BaudRate] : 19200;
    if (com != INVALID_HANDLE_VALUE) return 0;
    wsprintfA(name, "COM%u", port);
    com = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (com == INVALID_HANDLE_VALUE) {
        W32sTrace("modem: %s cannot be opened (%lu)", name, GetLastError());
        return 1;
    }
    SetupComm(com, 4096, 4096);
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    GetCommState(com, &dcb);
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;      /* null-modem cables often leave CTS unconnected */
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(com, &dcb)) W32sTrace("modem: SetCommState %lu baud failed (%lu)", baud, GetLastError());
    /* Reads return at once with what has arrived; writes give up after 2 s. */
    memset(&t, 0, sizeof(t));
    t.ReadIntervalTimeout = MAXDWORD;
    t.WriteTotalTimeoutConstant = 2000;
    SetCommTimeouts(com, &t);
    PurgeComm(com, PURGE_RXCLEAR | PURGE_TXCLEAR);
    EscapeCommFunction(com, SETDTR);
    EscapeCommFunction(com, SETRTS);
    comBytesIn = comBytesOut = 0;
    W32sTrace("modem: %s open at %lu baud, 8N1", name, baud);
    return 0;
}

void NetComClose(int hangup)
{
    if (com == INVALID_HANDLE_VALUE) return;
    if (hangup) {
        /* As the DOS code: drop DTR, which makes a modem hang up. */
        EscapeCommFunction(com, CLRDTR);
        Sleep(250);
    }
    CloseHandle(com);
    com = INVALID_HANDLE_VALUE;
    W32sTrace("modem: closed after %lu bytes in, %lu out", comBytesIn, comBytesOut);
}

DWORD NetComStatus(void);

/* Moves the received bytes into the ring buffer the netplay code reads. */
void NetComPoll(void)
{
    BYTE buf[512];
    DWORD n = 0, i;
    COMSTAT st;
    DWORD errors;
    if (com == INVALID_HANDLE_VALUE) return;
    {
        static DWORD last;
        DWORD now = GetTickCount();
        if (now - last >= 5000) { last = now; W32sTrace("modem: %lu bytes in, %lu out, status %04lX", comBytesIn, comBytesOut, NetComStatus()); }
    }
    // Not ClearCommError's queue count: Windows NT 3.1's serial driver reports 0 there. The read
    // timeouts (ReadIntervalTimeout MAXDWORD) make ReadFile return at once with what has arrived.
    ClearCommError(com, &errors, &st);
    if (!ReadFile(com, buf, sizeof(buf), &n, NULL) || !n) return;
    for (i = 0; i < n; ++i) {
        unsigned int next = (modemtail + 1) & 2047;
        if (next == modemhead) break;                     /* full: drop, as the DOS handler wraps */
        modembuffer[modemtail] = buf[i];
        modemtail = next;
    }
    comBytesIn += n;
}

/* Returns 1 when the byte was sent. */
int NetComSend(unsigned char c)
{
    DWORD n = 0;
    if (com == INVALID_HANDLE_VALUE) return 0;
    if (!WriteFile(com, &c, 1, &n, NULL) || n != 1) return 0;
    ++comBytesOut;
    return 1;
}

/* Modem status lines: MS_RING_ON, MS_RLSD_ON (carrier), MS_DSR_ON, MS_CTS_ON. */
DWORD NetComStatus(void)
{
    DWORD s = 0;
    if (com == INVALID_HANDLE_VALUE || !GetCommModemStatus(com, &s)) return 0;
    return s;
}

/* The ROM an IPX or modem command line names (zloaderw.c), loaded once the chat window opens (gui.asm). */
char DOSNetRom[29];
