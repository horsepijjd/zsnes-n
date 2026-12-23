#include "netplat.h"
#include "netcrypt.h"
#include <stdio.h>
#include <stdlib.h>
#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include <wolfssl/wolfcrypt/ecc.h>
#include <wolfssl/wolfcrypt/random.h>
#include "../dos/netca.h"
#ifdef __DJGPP__
#include "../dos/netrng.h"
#elif defined(_WIN32)
#include "winrng.h"
#ifdef WOLFSSL_AESNI
#include "../../../third_party/win-aes.h"
#endif
#elif defined(WOLFSSL_AESNI)
#include <wolfssl/wolfcrypt/cpuid.h>
#endif

#if !defined(WOLFSSL_TLS13) || !defined(WOLFSSL_DTLS13) || !defined(WOLFSSL_NO_TLS12)
#error ZSNES 1.39N needs a TLS 1.3 and DTLS 1.3 only wolfSSL build
#endif

#ifdef ZSNES_W32S
/* Handshake timing in the Win32s port's trace file (Trace=1 in the INI file). */
extern void W32sTrace(const char *, ...);
#define NC_TRACE(args) W32sTrace args
#else
#define NC_TRACE(args)
#endif

typedef struct {
    SOCKET socket;
    WOLFSSL_CTX *context;
    WOLFSSL *session;
    int gameplay_plain;
    SOCKET gameplay;
    unsigned char header[4];
    unsigned char record[8192];
    int header_used, record_len, record_used, record_read;
} NetCrypto;

enum { METHOD_STANDARD, METHOD_HYBRID, METHOD_AESNI };

typedef struct {
    const char *label;
    const char *cipher;
    int group;
    int highlight;
} Method;

static const Method methods[] = {
    {"X25519+ML-KEM-768", NULL, WOLFSSL_X25519MLKEM768, METHOD_HYBRID},
    {"P256+ML-KEM-768", NULL, WOLFSSL_SECP256R1MLKEM768, METHOD_HYBRID},
    {"P384+ML-KEM-1024", NULL, WOLFSSL_SECP384R1MLKEM1024, METHOD_HYBRID},
    {"X25519", NULL, WOLFSSL_ECC_X25519, METHOD_STANDARD},
    {"P256", NULL, WOLFSSL_ECC_SECP256R1, METHOD_STANDARD},
    {"P384", NULL, WOLFSSL_ECC_SECP384R1, METHOD_STANDARD},
    {"AES-128-GCM", "TLS13-AES128-GCM-SHA256", 0, METHOD_AESNI},
    {"AES-256-GCM", "TLS13-AES256-GCM-SHA384", 0, METHOD_AESNI},
    {"CHACHA20-POLY1305", "TLS13-CHACHA20-POLY1305-SHA256", 0, METHOD_STANDARD},
};
enum { GROUPS = 6, METHODS = sizeof(methods) / sizeof(methods[0]) };
static NetCrypto active = {INVALID_SOCKET, NULL, NULL, 0, INVALID_SOCKET};
static const unsigned char data_request[] = "\x7eZNDATA1";
static const unsigned char gameplay_marker[] = "\x7fZNGAME1";
enum { DATA_PREFIX = sizeof data_request - 1, DATA_TOKEN = 32, FRAME_LIMIT = 17 };
static int mode, force, custom, verify = 1;
static int next_mode = -1;
static int ca_interval, require_warmup;
#ifndef __DJGPP__
static int managed_roots;
#endif
static unsigned methods_policy[METHODS];
static int loaded;
static char config_directory[1024];
static const char *status = "NO ENCRYPTED CONNECTION";
static const char *authentication = "";
static char cipher_name[80], group_name[40];

/* The emulator changes working directories when it opens a ROM. */
extern char CMDLineStr[];
void NetCryptoConfigDirectory(void)
{
    char absolute[1024];
    const char *file = CMDLineStr;
    char *p, *last = NULL;
#ifdef NET_POSIX
    if (*file == '/' || *file == '\\' || (file[0] && file[1] == ':')) {
        if (strlen(file) >= sizeof absolute) return;
        strcpy(absolute, file);
    } else {
        size_t length;
        if (!getcwd(absolute, sizeof absolute)) return;
        length = strlen(absolute);
        if (length + strlen(file) + 1 >= sizeof absolute) return;
        strcat(absolute, "/");
        strcat(absolute, file);
    }
#else
    DWORD length = GetFullPathNameA(file, sizeof absolute, absolute, NULL);
    if (!length || length >= sizeof absolute) return;
#endif
    for (p = absolute; *p; ++p) if (*p == '/' || *p == '\\') last = p;
    if (last) {
        last[1] = 0;
        strcpy(config_directory, absolute);
    }
}

int NetCryptoConfigPath(char *out, size_t capacity, const char *name)
{
    size_t prefix;
    if (!config_directory[0]) NetCryptoConfigDirectory();
    prefix = strlen(config_directory);
    if (prefix + strlen(name) >= capacity) return 0;
    memcpy(out, config_directory, prefix);
    strcpy(out + prefix, name);
    return 1;
}

static void load_settings(void)
{
    char path[1024];
    unsigned saved[METHODS];
    int m, f, c, v, i, valid;
    FILE *file;
    if (loaded) return;
    loaded = 1;
    if (!NetCryptoConfigPath(path, sizeof path, "ZNET.CFG")) return;
    file = fopen(path, "r");
    if (!file) return;
    valid = fscanf(file, "ZNET1 %d %d %d %d", &m, &f, &c, &v) == 4;
    for (i = 0; valid && i < METHODS; ++i) {
        valid = fscanf(file, "%u", &saved[i]) == 1 && saved[i] <= 2;
    }
    if (valid && (fscanf(file, "%d", &ca_interval) != 1 || ca_interval < 0 || ca_interval > 2))
        ca_interval = 0;
    if (valid && (fscanf(file, "%d", &require_warmup) != 1 || require_warmup != 1))
        require_warmup = 0;
#ifndef __DJGPP__
    if (valid && (fscanf(file, "%d", &managed_roots) != 1 || managed_roots != 1))
        managed_roots = 0;
#endif
    fclose(file);
    if (!valid || m < NET_CRYPTO_OFF || m > NET_CRYPTO_DATA) return;
    mode = m;
    force = !!f;
    custom = !!c;
    verify = !!v;
    memcpy(methods_policy, saved, sizeof saved);
}

static void save_settings(void)
{
    char path[1024];
    int i;
    FILE *file;
    if (!NetCryptoConfigPath(path, sizeof path, "ZNET.CFG")) return;
    file = fopen(path, "w");
    if (!file) return;
    fprintf(file, "ZNET1 %d %d %d %d", mode, force, custom, verify);
    for (i = 0; i < METHODS; ++i) fprintf(file, " %u", methods_policy[i]);
    fprintf(file, " %d %d", ca_interval, require_warmup);
#ifndef __DJGPP__
    fprintf(file, " %d", managed_roots);
#endif
    fputc('\n', file);
    fclose(file);
}

static int crypto_ready(void)
{
    static int initialized;
    if (!initialized) {
#if defined(_WIN32) && defined(WOLFSSL_AESNI)
        if (ConfigureWolfAes() != 0) return 0;
#endif
        NC_TRACE(("crypto: wolfSSL_Init"));
        initialized = wolfSSL_Init() == WOLFSSL_SUCCESS;
        NC_TRACE(("crypto: wolfSSL_Init returned, %d", initialized));
    }
    return initialized;
}

#ifdef _WIN32
/* -1 not known yet, else whether the Windows roots could not be loaded (the managed store is used). */
static int windows_roots_failed = -1;
#endif

static int load_roots(WOLFSSL_CTX *context)
{
#ifdef _WIN32
    if (!managed_roots) {
        windows_roots_failed = !WinNetLoadRoots(context);
        if (!windows_roots_failed) return 1;
    }
#elif !defined(__DJGPP__)
    if (!managed_roots) return wolfSSL_CTX_load_system_CA_certs(context) == WOLFSSL_SUCCESS;
#endif
#ifndef __DJGPP__
    if (managed_roots)
#endif
        NetCAUpdate(ca_interval, 0, require_warmup);
    return NetCATrust(context);
}

int NetCryptoMode(void)
{
    load_settings();
    return mode;
}

int NetCryptoForced(void)
{
    load_settings();
    return force;
}

void NetCryptoSetNextMode(int selected)
{
    next_mode = selected;
}

void NetCryptoAdvertise(void)
{
    extern void CartSend(const unsigned char *, unsigned);
    unsigned char policy[3];
    policy[0] = 'E';
    policy[1] = (unsigned char)NetCryptoMode();
    policy[2] = (unsigned char)NetCryptoForced();
    CartSend(policy, sizeof policy);
}

static int no_data(void)
{
    int error = NetSocketError();
#ifdef NET_POSIX
    return error == EWOULDBLOCK || error == EAGAIN || error == EINTR;
#else
    return error == WSAEWOULDBLOCK || error == WSAEINTR;
#endif
}

static int socket_read(WOLFSSL *ssl, char *data, int len, void *arg)
{
    int n = recv(*(SOCKET *)arg, data, len, 0);
    (void)ssl;
    if (n > 0) return n;
    if (n == 0) return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return no_data() ? WOLFSSL_CBIO_ERR_WANT_READ : WOLFSSL_CBIO_ERR_GENERAL;
}

static int socket_write(WOLFSSL *ssl, char *data, int len, void *arg)
{
    int n = send(*(SOCKET *)arg, data, len, NET_SEND_FLAG);
    (void)ssl;
    if (n > 0) return n;
    return no_data() ? WOLFSSL_CBIO_ERR_WANT_WRITE : WOLFSSL_CBIO_ERR_GENERAL;
}

static int set_algorithms(WOLFSSL_CTX *context)
{
    char ciphers[128] = "";
    int groups[GROUPS], count = 0, i, policy;
    for (policy = 1; policy >= 0; --policy) {
        for (i = 0; i < METHODS; ++i) {
            if (methods_policy[i] != (unsigned)policy) continue;
            if (methods[i].group) groups[count++] = methods[i].group;
            else {
                if (ciphers[0]) strcat(ciphers, ":");
                strcat(ciphers, methods[i].cipher);
            }
        }
    }
    return count && ciphers[0] &&
        wolfSSL_CTX_set_groups(context, groups, count) == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_set_cipher_list(context, ciphers) == WOLFSSL_SUCCESS;
}

static int generated_identity(WOLFSSL_CTX *context)
{
    WC_RNG rng;
    ecc_key key;
    Cert cert;
    unsigned char certificate[2048], private_key[256];
    int size, key_size, ok = 0;
    if (wc_InitRng(&rng) != 0) return 0;
    if (wc_ecc_init(&key) == 0) {
        if (wc_ecc_make_key_ex(&rng, 32, &key, ECC_SECP256R1) == 0 && wc_InitCert(&cert) == 0) {
            cert.sigType = CTC_SHA256wECDSA;
            cert.daysValid = 1;
            strcpy(cert.subject.commonName, "ZSNES-N Netplay");
            size = wc_MakeCert_ex(&cert, certificate, sizeof certificate, ECC_TYPE, &key, &rng);
            if (size > 0) {
                size = wc_SignCert_ex(size, cert.sigType, certificate, sizeof certificate, ECC_TYPE, &key, &rng);
                key_size = wc_EccKeyToDer(&key, private_key, sizeof private_key);
                ok = size > 0 && key_size > 0 &&
                    wolfSSL_CTX_use_certificate_buffer(context, certificate, size, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS &&
                    wolfSSL_CTX_use_PrivateKey_buffer(context, private_key, key_size, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS;
            }
        }
        wc_ecc_free(&key);
    }
    {
        volatile unsigned char *p = private_key;
        for (size = 0; size < sizeof private_key; ++size) p[size] = 0;
    }
    wc_FreeRng(&rng);
    return ok;
}

static int identity(WOLFSSL_CTX *context)
{
    char path[1024];
    if (!custom) return generated_identity(context);
    return NetCryptoConfigPath(path, sizeof path, "ZSNES.PEM") &&
        wolfSSL_CTX_use_certificate_chain_file(context, path) == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_use_PrivateKey_file(context, path, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_check_private_key(context) == WOLFSSL_SUCCESS;
}

static int wait_socket(SOCKET socket, int write, long milliseconds)
{
    fd_set sockets;
    struct timeval timeout;
    FD_ZERO(&sockets);
    FD_SET(socket, &sockets);
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    return select(socket + 1, write ? NULL : &sockets, write ? &sockets : NULL, NULL, &timeout);
}

int NetCryptoActive(SOCKET socket)
{
    return active.session && active.socket == socket;
}

int NetCryptoTCPData(SOCKET socket)
{
    return NetCryptoActive(socket) && active.gameplay != INVALID_SOCKET;
}

void NetCryptoClose(SOCKET socket)
{
    if (socket != active.socket || socket == INVALID_SOCKET) return;
    if (active.session) wolfSSL_free(active.session);
    if (active.context) wolfSSL_CTX_free(active.context);
    NetClose(&active.gameplay);
    active.session = NULL;
    active.context = NULL;
    active.socket = INVALID_SOCKET;
    active.gameplay_plain = 0;
    active.header_used = active.record_len = active.record_used = active.record_read = 0;
    status = "NO ENCRYPTED CONNECTION";
    authentication = "";
    cipher_name[0] = group_name[0] = 0;
}

static int tls_read(void *data, int len, int flags)
{
    int n = flags & MSG_PEEK ? wolfSSL_peek(active.session, data, len) : wolfSSL_read(active.session, data, len);
    int error;
    if (n > 0) return n;
    error = wolfSSL_get_error(active.session, n);
    return error == WOLFSSL_ERROR_WANT_READ || error == WOLFSSL_ERROR_WANT_WRITE ? 0 : -1;
}

static int tls_write(const void *data, int len)
{
    NetMillis started = NetTicks();
    int used = 0, n, error;
    while (used < len && (NetMillis)(NetTicks() - started) < 2000) {
        n = wolfSSL_write(active.session, (const char *)data + used, len - used);
        if (n > 0) used += n;
        else {
            error = wolfSSL_get_error(active.session, n);
            if (error != WOLFSSL_ERROR_WANT_READ && error != WOLFSSL_ERROR_WANT_WRITE) break;
            if (wait_socket(active.socket, error == WOLFSSL_ERROR_WANT_WRITE, 25) < 0) break;
        }
    }
    return used == len ? used : -1;
}

static int plain_read(SOCKET socket, void *data, int len)
{
    int n = recv(socket, data, len, 0);
    if (n > 0) return n;
    return n < 0 && no_data() ? 0 : -1;
}

/* The pairing exchange runs before either socket carries netplay traffic. */
static int read_bytes(SOCKET socket, unsigned char *data, int len, NetMillis started)
{
    int used = 0, n;
    while (used < len && (NetMillis)(NetTicks() - started) < 5000) {
        n = socket == active.socket ? tls_read(data + used, len - used, 0) :
                                      plain_read(socket, data + used, len - used);
        if (n < 0) return 0;
        used += n;
        if (!n && wait_socket(socket, 0, 25) < 0) return 0;
    }
    return used == len;
}

static int write_plain(SOCKET socket, const unsigned char *data, int len)
{
    NetMillis started = NetTicks();
    int used = 0, n;
    while (used < len && (NetMillis)(NetTicks() - started) < 2000) {
        n = send(socket, (const char *)data + used, len - used, NET_SEND_FLAG);
        if (n > 0) used += n;
        else if (n == 0 || !no_data() || wait_socket(socket, 1, 25) < 0) break;
    }
    return used == len;
}

static void no_delay(SOCKET socket)
{
    int one = 1;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
}

static SOCKET dial_gameplay(const struct sockaddr_storage *address, NetAddrLen length)
{
    SOCKET side = socket(address->ss_family, SOCK_STREAM, IPPROTO_TCP);
    if (side != INVALID_SOCKET && NetBlocking(side, 0) == 0) {
        if (connect(side, (const struct sockaddr *)address, length) == 0) {
            no_delay(side);
            return side;
        }
        if (NetConnectPending() && wait_socket(side, 1, 4000) > 0) {
            int error;
            NetAddrLen size = sizeof error;
            if (getsockopt(side, SOL_SOCKET, SO_ERROR, (char *)&error, &size) == 0) {
#ifdef __DJGPP__
                /* Watt-32 reports completed non-blocking connects as EISCONN. */
                if (error == EISCONN) error = 0;
#endif
                if (!error) {
                    no_delay(side);
                    return side;
                }
            }
        }
    }
    NetClose(&side);
    return INVALID_SOCKET;
}

static int same_ip(const struct sockaddr_storage *a, const struct sockaddr_storage *b)
{
    if (a->ss_family != b->ss_family) return 0;
    if (a->ss_family == AF_INET)
        return ((const struct sockaddr_in *)a)->sin_addr.s_addr == ((const struct sockaddr_in *)b)->sin_addr.s_addr;
    if (a->ss_family == AF_INET6)
        return !memcmp(&((const struct sockaddr_in6 *)a)->sin6_addr,
                       &((const struct sockaddr_in6 *)b)->sin6_addr, sizeof(struct in6_addr));
    return 0;
}

static int tcp_data_pair(int server, SOCKET listener)
{
    struct sockaddr_storage address, source;
    NetAddrLen length = sizeof address;
    unsigned char offer[DATA_PREFIX + DATA_TOKEN];
    unsigned char binding[DATA_PREFIX + DATA_TOKEN];
    unsigned char ready = 1;
    SOCKET side = INVALID_SOCKET;
    NetMillis started = NetTicks();
    if (getpeername(active.socket, (struct sockaddr *)&address, &length)) return 0;
    if (server) {
        WC_RNG rng;
        int error;
        if (listener == INVALID_SOCKET || wc_InitRng(&rng) != 0) return 0;
        memcpy(offer, data_request, DATA_PREFIX);
        error = wc_RNG_GenerateBlock(&rng, offer + DATA_PREFIX, DATA_TOKEN);
        wc_FreeRng(&rng);
        if (error || tls_write(offer, sizeof offer) != sizeof offer) return 0;
        while ((NetMillis)(NetTicks() - started) < 5000) {
            NetAddrLen size = sizeof source;
            if (wait_socket(listener, 0, 50) <= 0) continue;
            side = accept(listener, (struct sockaddr *)&source, &size);
            if (side == INVALID_SOCKET) continue;
            if (same_ip(&address, &source) && NetBlocking(side, 0) == 0 &&
                read_bytes(side, binding, sizeof binding, started) &&
                !memcmp(binding, gameplay_marker, DATA_PREFIX) &&
                !memcmp(binding + DATA_PREFIX, offer + DATA_PREFIX, DATA_TOKEN))
                break;
            NetClose(&side);
        }
        if (side == INVALID_SOCKET || tls_write(&ready, 1) != 1) goto fail;
        no_delay(side);
    } else {
        if (tls_write(data_request, DATA_PREFIX) != DATA_PREFIX ||
            !read_bytes(active.socket, offer, sizeof offer, started) ||
            memcmp(offer, data_request, DATA_PREFIX)) return 0;
        side = dial_gameplay(&address, length);
        if (side == INVALID_SOCKET) return 0;
        memcpy(binding, gameplay_marker, DATA_PREFIX);
        memcpy(binding + DATA_PREFIX, offer + DATA_PREFIX, DATA_TOKEN);
        if (!write_plain(side, binding, sizeof binding) ||
            !read_bytes(active.socket, &ready, 1, started) || ready != 1) goto fail;
    }
    active.gameplay = side;
    return 1;
fail:
    NetClose(&side);
    return 0;
}

static int tcp_data_negotiate(int requested, int server, int negotiated, SOCKET listener)
{
    unsigned char request[DATA_PREFIX];
    NetMillis started = NetTicks();
    if (!server) return requested != NET_CRYPTO_DATA || tcp_data_pair(0, INVALID_SOCKET);
    if (negotiated || force) {
        if (requested != NET_CRYPTO_DATA) return 1;
    } else {
        int n;
        do {
            n = tls_read(request, 1, MSG_PEEK);
            if (n < 0) return 0;
            if (n > 0) {
                if (request[0] != data_request[0]) return 1;
                break;
            }
            if (wait_socket(active.socket, 0, 25) < 0) return 0;
        } while ((NetMillis)(NetTicks() - started) < 500);
        if (!n) return 1; /* A direct All-mode guest waits for the host greeting. */
    }
    return read_bytes(active.socket, request, sizeof request, started) &&
           !memcmp(request, data_request, sizeof request) && tcp_data_pair(1, listener);
}

void NetCryptoPrepare(void)
{
#ifdef ZSNES_W32S
    /* Win32s, NT 3.1 and Windows 95 RTM collect their timing entropy here, before the connection,
       because it can take longer than the server and the peer wait for a handshake. */
    load_settings();
    if (mode != NET_CRYPTO_OFF) WinNetEntropyPrepare();
#endif
}
int NetCryptoStart(SOCKET socket, int udp, int server, const char *hostname, SOCKET listener)
{
    WOLFSSL_METHOD *method;
    NetMillis started, retry;
    int result, error, requested, negotiated = next_mode >= 0;
    const char *failure = "D/TLS HANDSHAKE FAILED";
    load_settings();
    if (active.socket != INVALID_SOCKET) return 0;
    requested = negotiated ? next_mode : mode;
    next_mode = -1;
    if (force && mode != requested) return 0;
    status = "PLAINTEXT";
    authentication = "";
    if (requested == NET_CRYPTO_OFF) return 1;
    if (server && !force && !negotiated) {
        unsigned char first[2080];
        result = wait_socket(socket, 0, udp ? 5000 : 500);
        if (result == 0 && !udp) return 1; /* Older direct guests wait for the greeting. */
        if (result <= 0) return 0;
        result = recv(socket, (char *)first, udp ? sizeof first : 1, MSG_PEEK);
        if (result <= 0) return 0;
        if (first[0] != 22 || (udp && (result < 3 || first[1] != 254 || first[2] != 253)))
            return 1;
    }
#ifdef __DJGPP__
    if (!DOSNetEntropyPrepare(require_warmup)) {
        status = require_warmup ? "RNG WARMUP REQUIRED" : "RNG INITIALIZATION FAILED";
        return 0;
    }
#endif
    NC_TRACE(("crypto: setup starts"));
    if (!crypto_ready()) goto fail;
    NC_TRACE(("crypto: wolfSSL ready"));
    if (NetBlocking(socket, 0)) goto fail;
    NC_TRACE(("crypto: socket non-blocking"));
    active.socket = socket;
    method = udp ? (server ? wolfDTLSv1_3_server_method() : wolfDTLSv1_3_client_method()) :
                   (server ? wolfTLSv1_3_server_method() : wolfTLSv1_3_client_method());
    active.context = wolfSSL_CTX_new(method);
    if (!active.context || !set_algorithms(active.context)) goto fail;
    NC_TRACE(("crypto: context ready"));
    wolfSSL_SetIORecv(active.context, socket_read);
    wolfSSL_SetIOSend(active.context, socket_write);
    wolfSSL_CTX_set_verify(active.context, !server && verify ? WOLFSSL_VERIFY_PEER : WOLFSSL_VERIFY_NONE, NULL);
    if (server) {
        if (!identity(active.context) || wolfSSL_CTX_no_ticket_TLSv13(active.context) != 0) {
            failure = "HOST CERTIFICATE ERROR";
            goto fail;
        }
    } else if (verify && !load_roots(active.context)) {
        failure = "CA STORE ERROR";
        goto fail;
    }
    NC_TRACE(("crypto: roots and identity ready"));
    active.session = wolfSSL_new(active.context);
    if (!active.session) goto fail;
    NC_TRACE(("crypto: session ready"));
    wolfSSL_SetIOReadCtx(active.session, &active.socket);
    wolfSSL_SetIOWriteCtx(active.session, &active.socket);
    if (udp) {
        struct sockaddr_storage address;
        NetAddrLen length = sizeof address;
        if (getpeername(socket, (struct sockaddr *)&address, &length) ||
            wolfSSL_dtls_set_peer(active.session, &address, length) != WOLFSSL_SUCCESS ||
            wolfSSL_dtls_set_mtu(active.session, 1150) != WOLFSSL_SUCCESS) goto fail;
        wolfSSL_dtls_set_using_nonblock(active.session, 1);
        wolfSSL_dtls13_set_send_more_acks(active.session, 1);
    }
    if (!server && hostname && *hostname) {
        char unbracketed[256];
        struct in_addr ip;
        size_t length = strlen(hostname);
        int numeric;
        if (length > 2 && length < sizeof unbracketed && hostname[0] == '[' && hostname[length - 1] == ']') {
            memcpy(unbracketed, hostname + 1, length - 2);
            unbracketed[length - 2] = 0;
            hostname = unbracketed;
        }
        numeric = strchr(hostname, ':') != NULL;
        ip.s_addr = inet_addr(hostname);
        numeric |= ip.s_addr != INADDR_NONE;
        if (!numeric && wolfSSL_UseSNI(active.session, WOLFSSL_SNI_HOST_NAME, hostname,
                                      (unsigned short)strlen(hostname)) != WOLFSSL_SUCCESS) goto fail;
        if (verify && (numeric ? wolfSSL_check_ip_address(active.session, hostname) :
                                wolfSSL_check_domain_name(active.session, hostname)) != WOLFSSL_SUCCESS) goto fail;
    } else if (!server && verify) goto fail;
    retry = started = NetTicks();
    NC_TRACE(("crypto: %s %s handshake starts", udp ? "DTLS" : "TLS", server ? "server" : "client"));
    do {
#ifdef ZSNES_W32S
        NetMillis call = NetTicks();
#endif
        result = server ? wolfSSL_accept(active.session) : wolfSSL_connect(active.session);
#ifdef ZSNES_W32S
        if ((NetMillis)(NetTicks() - call) >= 50)
            NC_TRACE(("crypto: handshake step %d after %lu ms took %lu ms", result, (unsigned long)(call - started), (unsigned long)(NetTicks() - call)));
#endif
        if (result == WOLFSSL_SUCCESS) {
            const char *cipher = wolfSSL_get_cipher_name(active.session);
            int group = wolfSSL_get_negotiated_group(active.session);
            const char *name = group > 0 ? wolfSSL_group_to_name(active.session, group) : NULL;
            /* Legacy save packets can use all 2048 payload bytes. */
            if (udp && wolfSSL_dtls_set_mtu(active.session, 2080) != WOLFSSL_SUCCESS) goto fail;
            if (udp && (requested == NET_CRYPTO_DATA || (server && !negotiated && !force))) {
                unsigned char message[sizeof data_request - 1];
                NetMillis start = NetTicks(), last = start - 250;
                result = 0;
                do {
                    if (!server && (NetMillis)(NetTicks() - last) >= 250) {
                        if (NetCryptoWrite(socket, data_request, sizeof message, NET_SEND_FLAG) != sizeof message) break;
                        last = NetTicks();
                    }
                    result = NetCryptoRead(socket, message, sizeof message, server ? MSG_PEEK : 0);
                    if (result) break;
                    wait_socket(socket, 0, 25);
                } while ((NetMillis)(NetTicks() - start) < 4000);
                if (result == sizeof message && !memcmp(message, data_request, sizeof message)) {
                    if (server &&
                        (NetCryptoRead(socket, message, sizeof message, 0) != sizeof message ||
                         NetCryptoWrite(socket, message, sizeof message, NET_SEND_FLAG) != sizeof message)) goto fail;
                    active.gameplay_plain = 1;
                } else if (requested == NET_CRYPTO_DATA) goto fail;
            }
            if (!udp && !tcp_data_negotiate(requested, server, negotiated, listener)) {
                failure = "TCP DATA PAIRING FAILED";
                goto fail;
            }
            status = udp ? (active.gameplay_plain ? "DATA - DTLS 1.3" : "ALL - DTLS 1.3") :
                           (active.gameplay != INVALID_SOCKET ? "DATA - TLS 1.3" : "ALL - TLS 1.3");
            authentication = server ? (custom ? "LOCAL PEM CERTIFICATE" : "SELF-SIGNED HOST CERTIFICATE") :
                             (verify ? "CERTIFICATE VERIFIED" : "CERTIFICATE VERIFICATION OFF");
            snprintf(cipher_name, sizeof cipher_name, "%s", cipher ? cipher : "");
            snprintf(group_name, sizeof group_name, "%s", name ? name : "");
            NC_TRACE(("crypto: %s, %s, %s after %lu ms", status, cipher_name, group_name, (unsigned long)(NetTicks() - started)));
            return 1;
        }
        error = wolfSSL_get_error(active.session, result);
        if (error != WOLFSSL_ERROR_WANT_READ && error != WOLFSSL_ERROR_WANT_WRITE) break;
        result = wait_socket(socket, error == WOLFSSL_ERROR_WANT_WRITE, 100);
        if (result < 0) break;
        if (udp && (NetMillis)(NetTicks() - retry) >=
                   1000u * wolfSSL_dtls_get_current_timeout(active.session)) {
            if (wolfSSL_dtls_got_timeout(active.session) != WOLFSSL_SUCCESS) break;
            retry = NetTicks();
        }
    } while ((NetMillis)(NetTicks() - started) < 8000);
    NC_TRACE(("crypto: handshake failed after %lu ms, error %d", (unsigned long)(NetTicks() - started), error));
fail:
    NC_TRACE(("crypto: %s", failure));
    NetCryptoClose(socket);
    status = failure;
    return 0;
}

static int gameplay_datagram(const unsigned char *data, int len)
{
    if (len == 2 && data[0] == 16) return 1;
    return len >= 3 && (data[0] == 4 || data[0] == 5 || data[0] == 12 ||
                        data[0] == 13 || data[0] == 17);
}

static int tcp_data_read(void *data, int len, int flags)
{
    int n, need;
    if (!active.record_len) {
        need = active.header_used < 3 ? 3 : 4;
        n = tls_read(active.header + active.header_used, need - active.header_used, 0);
        if (n <= 0) return n;
        active.header_used += n;
        if (active.header_used < 3) return 0;
        need = active.header[1] | (active.header[2] << 8);
        if (active.header[0] == 1) {
            if (need < 2 || need > FRAME_LIMIT) return -1;
            if (active.header_used == 3) {
                n = tls_read(active.header + 3, 1, 0);
                if (n <= 0) return n;
                ++active.header_used;
            }
            if (active.header[3] & ~0x8a) return -1;
            active.record[0] = active.header[3];
            active.record_used = 1;
        } else if (active.header[0] != 0 || !need || need > sizeof active.record) {
            return -1;
        }
        active.record_len = need;
    }
    if (active.record_used < active.record_len) {
        need = active.record_len - active.record_used;
        n = active.header[0] == 1 ? plain_read(active.gameplay, active.record + active.record_used, need) :
                                    tls_read(active.record + active.record_used, need, 0);
        if (n <= 0) return n;
        active.record_used += n;
        if (active.record_used < active.record_len) return 0;
    }
    n = active.record_len - active.record_read;
    if (n > len) n = len;
    memcpy(data, active.record + active.record_read, n);
    if (!(flags & MSG_PEEK)) {
        active.record_read += n;
        if (active.record_read == active.record_len)
            active.header_used = active.record_len = active.record_used = active.record_read = 0;
    }
    return n;
}

int NetCryptoRead(SOCKET socket, void *data, int len, int flags)
{
    int n;
    if (!NetCryptoActive(socket)) return recv(socket, data, len, flags);
    if (active.gameplay != INVALID_SOCKET) return tcp_data_read(data, len, flags);
    if (active.gameplay_plain) {
        unsigned char packet[2080];
        n = recv(socket, (char *)packet, sizeof packet, MSG_PEEK);
        if (gameplay_datagram(packet, n)) {
            if (!(flags & MSG_PEEK)) n = recv(socket, (char *)packet, sizeof packet, 0);
            if (n <= 0) return n;
            if (n > len) n = len;
            memcpy(data, packet, n);
            return n;
        }
    }
    return tls_read(data, len, flags);
}

int NetCryptoWrite(SOCKET socket, const void *data, int len, int flags)
{
    int used = 0;
    if (!NetCryptoActive(socket)) return send(socket, data, len, flags);
    if (active.gameplay_plain && gameplay_datagram(data, len)) return send(socket, data, len, flags);
    if (active.gameplay == INVALID_SOCKET) return tls_write(data, len);
    while (used < len) {
        unsigned char header[3];
        int chunk = len - used;
        if (chunk > sizeof active.record) chunk = sizeof active.record;
        header[0] = 0;
        header[1] = (unsigned char)chunk;
        header[2] = (unsigned char)(chunk >> 8);
        if (tls_write(header, sizeof header) != sizeof header ||
            tls_write((const unsigned char *)data + used, chunk) != chunk) return -1;
        used += chunk;
    }
    return used;
}

int NetCryptoWriteFrame(const void *data, int len)
{
    const unsigned char *frame = data;
    unsigned char header[4];
    if (len < 2 || len > FRAME_LIMIT || (frame[0] & ~0x8a)) return -1;
    header[0] = 1;
    header[1] = (unsigned char)len;
    header[2] = 0;
    header[3] = frame[0];
    return write_plain(active.gameplay, frame + 1, len - 1) &&
           tls_write(header, sizeof header) == sizeof header ? 0 : -1;
}

int NetCryptoMethodHighlight(int row)
{
    if (row < 0 || row >= METHODS) return METHOD_STANDARD;
    if (methods[row].highlight == METHOD_HYBRID) return METHOD_HYBRID;
#ifdef WOLFSSL_AESNI
    if (methods[row].highlight == METHOD_AESNI) {
        static int aesni = -1;
        if (aesni < 0) {
#ifdef _WIN32
            aesni = WolfAesOsSupported() && IS_INTEL_AESNI(cpuid_get_flags());
#else
            aesni = IS_INTEL_AESNI(cpuid_get_flags()) != 0;
#endif
        }
        if (aesni) return METHOD_AESNI;
    }
#endif
    return METHOD_STANDARD;
}

const char *NetCryptoLine(int page, int row)
{
    if (page == 2) {
        if (row == 0) return status;
        if (row == 1) return cipher_name;
        if (row == 2) return group_name;
        if (row == 3) return authentication;
    }
    if (page == 1 && row >= 0 && row < METHODS) return methods[row].label;
    if (page == 0 && row == 6) return NetCAStatus();
    if (page == 0 && row == 8) {
        load_settings();
#ifdef _WIN32
        if (!managed_roots) {
            if (windows_roots_failed < 0) {
                /* Once, before the first connection: try the Windows roots (no CryptoAPI on Win32s). */
                WOLFSSL_CTX *probe = crypto_ready() ? wolfSSL_CTX_new(wolfTLSv1_3_client_method()) : NULL;
                windows_roots_failed = !probe || !WinNetLoadRoots(probe);
                if (probe) wolfSSL_CTX_free(probe);
            }
            return windows_roots_failed ? NetCASource(1) : "CA ROOTS: WINDOWS STORE";
        }
#elif !defined(__DJGPP__)
        if (!managed_roots) return "CA ROOTS: SYSTEM STORE";
#endif
        return NetCASource(0);
    }
#ifdef __DJGPP__
    if (page == 0 && row == 7) return DOSNetEntropyStatus();
#endif
    return "";
}

static int *crypto_option(int row)
{
    switch (row) {
    case 0: return &mode;
    case 1: return &force;
    case 2: return &custom;
    case 3: return &verify;
    case 4: return &ca_interval;
#ifdef __DJGPP__
    case 8: return &require_warmup;
#else
    case 8: return &managed_roots;
#endif
    default: return NULL;
    }
}

int NetCryptoValue(int page, int row)
{
    int *option;
    load_settings();
    if (page == 1 && row >= 0 && row < METHODS) return methods_policy[row];
    option = page == 0 ? crypto_option(row) : NULL;
    return option ? *option : 0;
}

void NetCryptoSelect(int page, int row, int value)
{
    int *option;
    load_settings();
    if (page == 1 && row >= 0 && row < METHODS && value >= 0 && value <= 2) {
        methods_policy[row] = value;
    } else if (page == 0) {
        if (row == 5) {
            if (crypto_ready()) NetCAUpdate(ca_interval, 1, require_warmup);
            return;
        }
        option = crypto_option(row);
        if (!option) return;
        if (row == 0 || row == 4) {
            if (value < 0 || value > 2) return;
            *option = value;
        } else {
#ifndef __DJGPP__
            if (option == &managed_roots && *option) NetCACancelAutomaticUpdate();
#endif
            *option = !*option;
        }
    } else return;
    save_settings();
}
