#ifndef ZSNES_NETCRYPTO_H
#define ZSNES_NETCRYPTO_H

enum { NET_CRYPTO_OFF, NET_CRYPTO_ALL, NET_CRYPTO_DATA };
int NetCryptoMode(void);
int NetCryptoForced(void);
void NetCryptoSetNextMode(int mode);
void NetCryptoAdvertise(void);
void NetCryptoPrepare(void);
int NetCryptoStart(SOCKET socket, int udp, int server, const char *hostname, SOCKET listener);
void NetCryptoClose(SOCKET socket);
int NetCryptoRead(SOCKET socket, void *data, int len, int flags);
int NetCryptoWrite(SOCKET socket, const void *data, int len, int flags);
int NetCryptoActive(SOCKET socket);
int NetCryptoTCPData(SOCKET socket);
int NetCryptoWriteFrame(const void *data, int len);
int NetCryptoMethodHighlight(int row);
const char *NetCryptoLine(int page, int row);
int NetCryptoValue(int page, int row);
void NetCryptoSelect(int page, int row, int value);

#endif
