#ifndef ZSNES_DOS_NETENTROPY_H
#define ZSNES_DOS_NETENTROPY_H

enum { DOS_ENTROPY_KEYS = 256 };
int DOSNetEntropyPrepare(int require_warmup);
int DOSNetEntropyPoll(unsigned x, unsigned y, unsigned buttons, const unsigned char *keys);
int DOSNetRandomSeed(unsigned char *, unsigned int);
const char *DOSNetEntropyStatus(void);

#endif
