#ifndef ZSNES_WINRNG_H
#define ZSNES_WINRNG_H

int WinNetRandomSeed(unsigned char *, unsigned int);
int WinNetLoadRoots(WOLFSSL_CTX *context);

#endif
