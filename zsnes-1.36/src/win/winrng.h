#ifndef ZSNES_WINRNG_H
#define ZSNES_WINRNG_H

int WinNetRandomSeed(unsigned char *, unsigned int);
int WinNetLoadRoots(WOLFSSL_CTX *context);
#ifdef ZSNES_W32S
int WinNetEntropyPrepare(void);
#endif

#endif
