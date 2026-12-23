/* IPX and modem (serial) netplay for Linux, behind the interfaces of the DOS port:

   - IPX: the functions and buffers dos/zsipx.asm calls. Packets go to the broadcast address on
     socket 0x869C, the DOS client's socket.
       1. Kernel IPX (AF_IPX datagram sockets), where the kernel has it. Mainline Linux removed
          IPX in 4.18, so on current kernels socket() fails with EAFNOSUPPORT.
       2. Otherwise DOSBox's IPX tunnel (IPXNET): IPX packets in UDP datagrams through an IPXNET
          server, such as DOSBox's "IPXNET STARTSERVER". The server is IPXNetServer in zsnes.cfg
          or the ZSNES_IPXNET environment variable (host or host:port, port 213 by default).
          This plays with DOS clients in DOSBox connected to the same server.
     When neither works, NetIPXError says why and the IPX window shows it.
   - Modem / null modem: termios on /dev/ttyS0 to /dev/ttyS3 for COM1 to COM4, or the device in
     ZSNES_SERIAL_DEVICE (for /dev/ttyUSB0 and the like: zsnes.cfg values are upper-cased).
     dos/modemapi.asm gives these the register interface of dos/modemrtn.asm; received bytes go
     into the ring buffer (modembuffer, modemhead, modemtail) the DOS interrupt handler fills.
   Everything runs from the emulator's thread: reads never block. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netipx/ipx.h>

#define IPX_SOCKET 0x869C
#define IPX_PACKET 576
#define IPXNET_HEADER 30
#define IPXNET_PORT 213

unsigned short ipx_initcode = 1;
unsigned char ipx_packet[IPX_PACKET];
unsigned int ipx_packet_size;
unsigned char ipx_packet_ready;
unsigned char ipx_read_packet[IPX_PACKET];

/* The reason IPX did not start, shown below UNABLE TO INIT IPX in the IPX window (guinetpl.inc). */
char NetIPXError[64];
/* IPXNetServer in zsnes.cfg (nopts.c). */
extern char NOptIPXNetServer[64];

static int ipxFd = -1, ipxTunnel;
static struct sockaddr_ipx ipxLocal;            /* kernel IPX */
static struct sockaddr_in ipxServer;            /* IPXNET */
static unsigned char ipxNode[6];                /* IPXNET: the address the server assigned */
static unsigned char ipxPending[IPX_PACKET];
static int ipxPendingSize = -1;
static unsigned ipxSends, ipxReceives;

static void Trace(const char *text)
{
    if (getenv("ZSNES_NET_TRACE")) fprintf(stderr, "zsnes net: %s\n", text);
}

static void SetError(const char *text)
{
    snprintf(NetIPXError, sizeof NetIPXError, "%s\r\n", text);
    Trace(text);
}

unsigned short NetIPXLocalId(void)
{
    struct timeval now;
    gettimeofday(&now, NULL);
    return (unsigned short)(now.tv_usec ^ (now.tv_sec << 4) ^ (getpid() * 40503u));
}

static void Put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

/* An IPXNET header: checksum FFFF, big-endian length, then destination and source (network,
   node, socket). A node is the client's IPv4 address and UDP port as the server sees them. */
static void TunnelHeader(unsigned char *h, unsigned length, const unsigned char *destNode, unsigned destSocket,
                         const unsigned char *srcNode, unsigned srcSocket)
{
    memset(h, 0, IPXNET_HEADER);
    Put16(h, 0xFFFF);
    Put16(h + 2, length);
    h[5] = 4;                                   /* packet type: IPX */
    memcpy(h + 10, destNode, 6);
    Put16(h + 16, destSocket);
    memcpy(h + 22, srcNode, 6);
    Put16(h + 28, srcSocket);
}

static int TunnelServer(void)
{
    char name[128], *colon;
    const char *setting = getenv("ZSNES_IPXNET");
    struct addrinfo hints, *found = NULL;
    unsigned port = IPXNET_PORT;
    if (!setting || !*setting) setting = NOptIPXNetServer;
    if (!*setting) return 0;
    snprintf(name, sizeof name, "%s", setting);
    colon = strrchr(name, ':');
    if (colon) { *colon = 0; port = (unsigned)atoi(colon + 1); }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(name, NULL, &hints, &found) || !found) { SetError("IPXNET SERVER NOT FOUND"); return -1; }
    memcpy(&ipxServer, found->ai_addr, sizeof ipxServer);
    ipxServer.sin_port = htons((unsigned short)(port ? port : IPXNET_PORT));
    freeaddrinfo(found);
    return 1;
}

/* Registers with the IPXNET server (as DOSBox does: an empty packet to socket 2 with zero
   addresses) and takes the node address from its answer. */
static int TunnelOpen(void)
{
    static const unsigned char zero[6];
    unsigned char packet[IPX_PACKET + IPXNET_HEADER];
    int tries, found = TunnelServer();
    if (found <= 0) {
        if (!found) SetError("NO IPX: SET IPXNETSERVER");
        return 0;
    }
    ipxFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (ipxFd < 0) { SetError("NO UDP SOCKET"); return 0; }
    if (connect(ipxFd, (struct sockaddr *)&ipxServer, sizeof ipxServer)) {
        SetError("IPXNET CONNECT FAILED");
        close(ipxFd);
        ipxFd = -1;
        return 0;
    }
    for (tries = 0; tries < 10; tries++) {
        fd_set readable;
        struct timeval wait = {0, 500000};
        TunnelHeader(packet, IPXNET_HEADER, zero, 2, zero, 2);
        send(ipxFd, packet, IPXNET_HEADER, 0);
        FD_ZERO(&readable);
        FD_SET(ipxFd, &readable);
        if (select(ipxFd + 1, &readable, NULL, NULL, &wait) > 0) {
            int n = (int)recv(ipxFd, packet, sizeof packet, 0);
            if (n >= IPXNET_HEADER && packet[16] == 0 && packet[17] == 2) {
                char text[64];
                memcpy(ipxNode, packet + 10, 6);
                fcntl(ipxFd, F_SETFL, fcntl(ipxFd, F_GETFL) | O_NONBLOCK);
                snprintf(text, sizeof text, "IPXNET node %u.%u.%u.%u:%u", ipxNode[0], ipxNode[1], ipxNode[2],
                         ipxNode[3], ipxNode[4] << 8 | ipxNode[5]);
                Trace(text);
                ipxTunnel = 1;
                return 1;
            }
        }
    }
    SetError("NO ANSWER FROM IPXNET SERVER");
    close(ipxFd);
    ipxFd = -1;
    return 0;
}

static int KernelOpen(void)
{
    struct sockaddr_ipx addr;
    socklen_t len = sizeof ipxLocal;
    int yes = 1;
    ipxFd = socket(AF_IPX, SOCK_DGRAM, AF_IPX);
    if (ipxFd < 0) return 0;
    setsockopt(ipxFd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    memset(&addr, 0, sizeof addr);
    addr.sipx_family = AF_IPX;
    addr.sipx_port = htons(IPX_SOCKET);
    if (bind(ipxFd, (struct sockaddr *)&addr, sizeof addr)) {
        /* An IPX socket exists but no interface has IPX: try the tunnel instead. */
        Trace(errno == EADDRNOTAVAIL || errno == ENETDOWN ? "kernel IPX has no interface" : "kernel IPX bind failed");
        close(ipxFd);
        ipxFd = -1;
        return 0;
    }
    memset(&ipxLocal, 0, sizeof ipxLocal);
    getsockname(ipxFd, (struct sockaddr *)&ipxLocal, &len);
    fcntl(ipxFd, F_SETFL, fcntl(ipxFd, F_GETFL) | O_NONBLOCK);
    Trace("kernel IPX socket 869C open");
    ipxTunnel = 0;
    return 1;
}

void ipx_init(void)
{
    ipx_initcode = 1;
    NetIPXError[0] = 0;
    if (ipxFd >= 0) { ipx_initcode = 0; return; }
    ipxPendingSize = -1;
    ipxSends = ipxReceives = 0;
    if (KernelOpen() || TunnelOpen()) ipx_initcode = 0;
}

void ipx_deinit(void)
{
    char text[64];
    if (ipxFd >= 0) close(ipxFd);
    ipxFd = -1;
    snprintf(text, sizeof text, "IPX closed after %u packets sent, %u received", ipxSends, ipxReceives);
    Trace(text);
}

void sendpacket(void)
{
    unsigned size = ipx_packet_size;
    if (ipxFd < 0) return;
    if (size > IPX_PACKET) size = IPX_PACKET;
    if (ipxTunnel) {
        static const unsigned char everyone[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        unsigned char packet[IPX_PACKET + IPXNET_HEADER];
        TunnelHeader(packet, IPXNET_HEADER + size, everyone, IPX_SOCKET, ipxNode, IPX_SOCKET);
        memcpy(packet + IPXNET_HEADER, ipx_packet, size);
        if (send(ipxFd, packet, IPXNET_HEADER + size, 0) >= 0) ++ipxSends;
    } else {
        struct sockaddr_ipx to;
        memset(&to, 0, sizeof to);
        to.sipx_family = AF_IPX;
        to.sipx_network = ipxLocal.sipx_network;
        memset(to.sipx_node, 0xFF, sizeof to.sipx_node);
        to.sipx_port = htons(IPX_SOCKET);
        to.sipx_type = 4;
        if (sendto(ipxFd, ipx_packet, size, 0, (struct sockaddr *)&to, sizeof to) >= 0) ++ipxSends;
    }
}

void checkpacket(void)
{
    ipx_packet_ready = 0;
    if (ipxFd < 0) return;
    while (ipxPendingSize < 0) {
        unsigned char packet[IPX_PACKET + IPXNET_HEADER];
        int n;
        if (ipxTunnel) {
            n = (int)recv(ipxFd, packet, sizeof packet, 0);
            if (n < 0) return;
            if (getenv("ZSNES_NET_TRACE") && ipxReceives < 4) {
                static int traced;
                if (traced++ < 6)
                    fprintf(stderr, "zsnes net: IPXNET packet %d bytes, to socket %02X%02X from %u.%u.%u.%u:%u socket %02X%02X\n",
                            n, packet[16], packet[17], packet[22], packet[23], packet[24], packet[25],
                            packet[26] << 8 | packet[27], packet[28], packet[29]);
            }
            /* Only packets for the ZSNES socket from another node (the server sends pings to 2). */
            if (n < IPXNET_HEADER || packet[16] != (IPX_SOCKET >> 8) || packet[17] != (IPX_SOCKET & 0xFF)) continue;
            if (!memcmp(packet + 22, ipxNode, 6)) continue;
            n -= IPXNET_HEADER;
            if (n > IPX_PACKET) n = IPX_PACKET;
            memcpy(ipxPending, packet + IPXNET_HEADER, n);
        } else {
            struct sockaddr_ipx from;
            socklen_t len = sizeof from;
            n = (int)recvfrom(ipxFd, ipxPending, sizeof ipxPending, 0, (struct sockaddr *)&from, &len);
            if (n < 0) return;
            /* Broadcasts come back to the sender: drop this computer's own. */
            if (!memcmp(from.sipx_node, ipxLocal.sipx_node, 6) && from.sipx_network == ipxLocal.sipx_network) continue;
        }
        ipxPendingSize = n;
        ++ipxReceives;
    }
    ipx_packet_ready = 1;
}

void read_packet(void)
{
    if (ipxPendingSize < 0) return;
    memset(ipx_read_packet, 0, sizeof ipx_read_packet);
    memcpy(ipx_read_packet, ipxPending, ipxPendingSize);
    ipxPendingSize = -1;
}

/* ---- serial port ---- */
extern unsigned char modembuffer[2048];
extern unsigned int modemhead, modemtail;
extern unsigned char ComNum;
extern unsigned int BaudRate;

static int com = -1;
static unsigned long comBytesIn, comBytesOut;
unsigned long NetComStatus(void);

/* BaudRate is the index of the DOS UART divisor table (modemrtn.asm BRateSel). */
static const speed_t baudRates[] = {B9600, B19200, B19200, B38400, B38400, B57600, B115200};

/* Returns 0 when the port is open. */
int NetComOpen(void)
{
    char name[96];
    const char *device = getenv("ZSNES_SERIAL_DEVICE");
    struct termios t;
    int lines = TIOCM_DTR | TIOCM_RTS;
    speed_t speed = BaudRate < sizeof baudRates / sizeof baudRates[0] ? baudRates[BaudRate] : B19200;
    if (com >= 0) return 0;
    if (device && *device) snprintf(name, sizeof name, "%s", device);
    else snprintf(name, sizeof name, "/dev/ttyS%u", ComNum >= 1 && ComNum <= 4 ? ComNum - 1 : 1);
    com = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (com < 0) {
        char text[128];
        snprintf(text, sizeof text, "%s cannot be opened: %s", name, strerror(errno));
        Trace(text);
        return 1;
    }
    if (!tcgetattr(com, &t)) {
        cfmakeraw(&t);
        t.c_cflag |= CLOCAL | CREAD;    /* modem lines are read with TIOCMGET, not used for flow */
        t.c_cflag &= ~CRTSCTS;          /* null-modem cables often leave CTS unconnected */
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        cfsetispeed(&t, speed);
        cfsetospeed(&t, speed);
        tcsetattr(com, TCSANOW, &t);
    }
    tcflush(com, TCIOFLUSH);
    ioctl(com, TIOCMBIS, &lines);
    comBytesIn = comBytesOut = 0;
    {
        char text[128];
        snprintf(text, sizeof text, "%s open, 8N1", name);
        Trace(text);
    }
    return 0;
}

void NetComClose(int hangup)
{
    char text[96];
    if (com < 0) return;
    if (hangup) {
        /* As the DOS code: drop DTR, which makes a modem hang up. */
        int dtr = TIOCM_DTR;
        ioctl(com, TIOCMBIC, &dtr);
        usleep(250000);
    }
    close(com);
    com = -1;
    snprintf(text, sizeof text, "serial port closed after %lu bytes in, %lu out", comBytesIn, comBytesOut);
    Trace(text);
}

/* Moves the received bytes into the ring buffer the netplay code reads. */
void NetComPoll(void)
{
    unsigned char buf[512];
    ssize_t n, i;
    if (com < 0) return;
    if (getenv("ZSNES_NET_TRACE")) {
        static time_t last;
        time_t now = time(NULL);
        if (now - last >= 5) {
            fprintf(stderr, "zsnes net: serial %lu bytes in, %lu out, lines %02lX\n", comBytesIn, comBytesOut, NetComStatus());
            last = now;
        }
    }
    n = read(com, buf, sizeof buf);
    if (n <= 0) return;
    for (i = 0; i < n; ++i) {
        unsigned int next = (modemtail + 1) & 2047;
        if (next == modemhead) break;   /* full: drop, as the DOS handler wraps */
        modembuffer[modemtail] = buf[i];
        modemtail = next;
    }
    comBytesIn += (unsigned long)n;
}

/* Returns 1 when the byte was sent. */
int NetComSend(unsigned char c)
{
    int tries;
    if (com < 0) return 0;
    for (tries = 0; tries < 200; tries++) {
        ssize_t n = write(com, &c, 1);
        if (n == 1) { ++comBytesOut; return 1; }
        if (n < 0 && errno != EAGAIN && errno != EINTR) return 0;
        usleep(1000);                   /* output queue full: up to 0.2 s, as a UART at 9600 baud */
    }
    return 0;
}

/* The modem lines as Win32 MS_*_ON bits (dos/modemapi.asm): 10h CTS, 20h DSR, 40h ring,
   80h carrier. A pseudo terminal has none, so it reports carrier and DSR on. */
unsigned long NetComStatus(void)
{
    int lines = 0;
    unsigned long s = 0;
    if (com < 0) return 0;
    if (ioctl(com, TIOCMGET, &lines)) return 0xA0;
    if (lines & TIOCM_CTS) s |= 0x10;
    if (lines & TIOCM_DSR) s |= 0x20;
    if (lines & TIOCM_RNG) s |= 0x40;
    if (lines & TIOCM_CAR) s |= 0x80;
    return s;
}

/* The ROM an IPX or modem command line names (zloaderw.c), loaded once the chat window opens (gui.asm). */
char DOSNetRom[29];
