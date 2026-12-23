/* Loopback benchmark for the same transports used by ZSNES-N. */
#include "win/netplat.h"
#include "win/netcrypt.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef __DJGPP__
#include <dpmi.h>
#elif defined(_WIN32)
typedef struct WOLFSSL_CTX WOLFSSL_CTX;
#include "win/winrng.h"

static int check_ca;
int NetBenchLoadWindowsRoots(WOLFSSL_CTX *context)
{
    return !check_ca && WinNetLoadRoots(context);
}
#endif

char CMDLineStr[] = "ZSNES.CFG";
void CartSend(const unsigned char *data, unsigned size) { (void)data; (void)size; }

#ifdef __DJGPP__
int NetStartup(void)
{
    return sock_init();
}
#endif

static unsigned long free_kib(void)
{
#ifdef __DJGPP__
    __dpmi_free_mem_info memory;
    if (__dpmi_get_free_memory_information(&memory) == 0 &&
        memory.total_number_of_free_pages != ~0UL)
        return memory.total_number_of_free_pages * 4;
#endif
    return 0;
}

static int ready(SOCKET socket, long milliseconds)
{
    fd_set readable;
    struct timeval timeout;
    FD_ZERO(&readable);
    FD_SET(socket, &readable);
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    return select(socket + 1, &readable, NULL, NULL, &timeout) > 0;
}

static int send_sample(SOCKET socket, unsigned char *data, int len, int game)
{
    if (game && NetCryptoTCPData(socket)) return NetCryptoWriteFrame(data, len) == 0;
    return NetCryptoWrite(socket, data, len, NET_SEND_FLAG) == len;
}

static int receive_sample(SOCKET socket, unsigned char *data, int len)
{
    int n, used = 0;
    NetMillis begin = NetTicks();
    while (used < len && (NetMillis)(NetTicks() - begin) < 4000) {
        if (!NetCryptoActive(socket) && !ready(socket, 25)) continue;
        n = NetCryptoRead(socket, data + used, len - used, 0);
        if (n < 0) return 0;
        used += n;
        /* The read call also services the separate Data gameplay socket. */
        if (!n && !NetCryptoTCPData(socket)) ready(socket, 5);
    }
    return used == len;
}

static int receive_datagram(SOCKET socket, unsigned char *data, int len, unsigned deadline)
{
    NetMillis begin = NetTicks();
    int n;
    while ((NetMillis)(NetTicks() - begin) < deadline) {
        if (!NetCryptoActive(socket) && !ready(socket, 25)) continue;
        n = NetCryptoRead(socket, data, len, 0);
        if (n) return n;
        ready(socket, 5);
    }
    return 0;
}

/* DOSBox-X slirp can drop individual UDP datagrams. Retry a sample and keep
   replying to the previous sequence number until the next sample arrives. */
static int udp_sample(SOCKET socket, unsigned char *expected, int len, int server,
                      unsigned sequence, int game, FILE *out, unsigned long *retries)
{
    unsigned char packet[128];
    int attempt, n;
    for (attempt = 0; attempt < 8; ++attempt) {
        if (!server && !send_sample(socket, expected, len, game)) return 0;
        n = receive_datagram(socket, packet, sizeof packet, server ? 500 : 350);
        if (n < 0) return 0;
        if (n == len && !memcmp(packet, expected, len)) {
            if (!server) return 1;
            if (!sequence) {
                fputs("traffic_start=1\n", out);
                fflush(out);
            }
            return send_sample(socket, expected, len, game);
        }
        if (server && sequence && n >= 3 &&
            ((unsigned)packet[1] | ((unsigned)packet[2] << 8)) == ((sequence - 1) & 65535) &&
            !send_sample(socket, packet, n, packet[0] == 5)) return 0;
        if (!server) ++*retries;
    }
    return 0;
}

static void finish_udp(SOCKET socket, unsigned char *last, int len, int server, int game)
{
    unsigned char done[] = {'D', 'O', 'N', 'E'};
    unsigned char packet[128];
    int attempt, n;
    if (!server) {
        send_sample(socket, done, sizeof done, 0);
        return;
    }
    for (attempt = 0; attempt < 8; ++attempt) {
        n = receive_datagram(socket, packet, sizeof packet, 500);
        if (n < 0 || (n == sizeof done && !memcmp(packet, done, sizeof done))) break;
        if (n == len && !memcmp(packet, last, len)) send_sample(socket, last, len, game);
    }
}

static void connection_details(FILE *out, const char *part)
{
    fprintf(out, "%s=%s\ncipher=%s\ngroup=%s\n", part,
            NetCryptoLine(2, 0), NetCryptoLine(2, 1), NetCryptoLine(2, 2));
    fflush(out);
}

int main(int argc, char **argv)
{
    unsigned long initial = free_kib(), connected = 0, final = 0, elapsed;
    SOCKET socket_fd = INVALID_SOCKET, listener = INVALID_SOCKET;
    unsigned char packet[128], expected[128];
    struct sockaddr_in address;
    NetAddrLen addr_len = sizeof address;
    int server, udp, port, count, i, j, len, game, one = 1, code = 1;
    unsigned long blocks = 0, retries = 0;
    NetMillis start;
    FILE *out;
#ifndef __DJGPP__
#ifndef _WIN32
    int check_ca;
#endif
#endif
    /* The Encryption window's CA ROOTS line for the settings in this directory. */
    if (argc == 2 && !strcmp(argv[1], "--roots")) {
        puts(NetCryptoLine(0, 8));
        return 0;
    }
#ifndef __DJGPP__
    if (argc == 2 && !strcmp(argv[1], "--download-ca")) {
        NetCryptoSelect(0, 5, 0);
        puts(NetCryptoLine(0, 6));
        return 0;
    }
    check_ca = argc == 6 && !strcmp(argv[5], "--check-ca");
    if (check_ca) --argc;
#endif
    if (argc != 5) return 2;
    server = !strcmp(argv[1], "host");
    out = server ? stdout : fopen("BENCH.OUT", "wt");
    if (!out) return 1;
    udp = !strcmp(argv[2], "udp");
    port = atoi(argv[3]);
    count = atoi(argv[4]);
    if (count <= 0 || NetStartup()) goto cleanup;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    address.sin_addr.s_addr = inet_addr(server ? "127.0.0.1" : argv[1]);
    socket_fd = socket(AF_INET, udp ? SOCK_DGRAM : SOCK_STREAM, 0);
    if (socket_fd == INVALID_SOCKET) goto cleanup;
    if (server) {
        if (bind(socket_fd, (struct sockaddr *)&address, sizeof address) ||
            getsockname(socket_fd, (struct sockaddr *)&address, &addr_len)) goto cleanup;
        if (!udp && listen(socket_fd, 4)) goto cleanup;
        fprintf(out, "PORT %u\n", (unsigned)ntohs(address.sin_port));
        fflush(out);
        if (!ready(socket_fd, 12000)) goto cleanup;
        if (udp) {
            unsigned char first[2080];
            if (recvfrom(socket_fd, (char *)first, sizeof first, MSG_PEEK,
                         (struct sockaddr *)&address, &addr_len) < 0) goto cleanup;
            if (connect(socket_fd, (struct sockaddr *)&address, addr_len)) goto cleanup;
        } else {
            listener = socket_fd;
            socket_fd = accept(listener, NULL, NULL);
            if (socket_fd == INVALID_SOCKET) goto cleanup;
        }
    } else {
#ifdef __DJGPP__
        if (udp && NetBindDatagrams(socket_fd, AF_INET)) goto cleanup;
#endif
        if (connect(socket_fd, (struct sockaddr *)&address, sizeof address)) goto cleanup;
    }
    if (!udp) setsockopt(socket_fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    start = NetTicks();
    if (!NetCryptoStart(socket_fd, udp, server, server ? NULL : argv[1], listener)) goto cleanup;
    fprintf(out, "handshake_ms=%lu\n", (unsigned long)(NetTicks() - start));
    connection_details(out, "mode");
    connected = free_kib();
    start = NetTicks();
    fflush(out);
    for (i = 0; i < count; ++i) {
        game = i % 60 != 0;
        len = game ? 17 : sizeof expected;
        expected[0] = game ? (udp ? 5 : 2) : 'C';
        for (j = 1; j < len; ++j) expected[j] = (unsigned char)(i + j);
        if (udp) {
            expected[1] = (unsigned char)i;
            expected[2] = (unsigned char)(i >> 8);
            if (!udp_sample(socket_fd, expected, len, server, i, game, out, &retries)) goto cleanup;
        } else if (!server) {
            if (!send_sample(socket_fd, expected, len, game) ||
                !receive_sample(socket_fd, packet, len) || memcmp(packet, expected, len)) goto cleanup;
        } else {
            if (!receive_sample(socket_fd, packet, len) || memcmp(packet, expected, len)) goto cleanup;
            if (i == 0) {
                fputs("traffic_start=1\n", out);
                fflush(out);
            }
            if (!send_sample(socket_fd, packet, len, game)) goto cleanup;
        }
        ++blocks;
    }
    elapsed = NetTicks() - start;
    final = free_kib();
    if (udp) finish_udp(socket_fd, expected, len, server, game);
    fprintf(out, "traffic_end=1\nroundtrips=%lu\ntraffic_ms=%lu\nudp_retries=%lu\n", blocks, elapsed, retries);
    fprintf(out, "free_initial_kib=%lu\nfree_connected_kib=%lu\nfree_final_kib=%lu\n",
            initial, connected, final);
    code = 0;
cleanup:
    if (code) {
        fprintf(out, "completed_before_error=%lu\n", blocks);
        connection_details(out, "error");
    }
    NetCryptoClose(socket_fd);
    NetClose(&socket_fd);
    NetClose(&listener);
    NetCleanup();
#ifndef __DJGPP__
    /* Give a background update a chance to reach the local test proxy. */
    if (check_ca) {
#ifdef _WIN32
        Sleep(1000);
#else
        sleep(1);
#endif
    }
#endif
    if (!server) fclose(out);
    return code;
}
