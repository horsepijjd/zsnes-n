#ifndef ZSNES_DOS_NETCA_H
#define ZSNES_DOS_NETCA_H

int NetCATrust(WOLFSSL_CTX *context);
void NetCAUpdate(int interval, int manual, int require_warmup);
#ifndef __DJGPP__
void NetCACancelAutomaticUpdate(void);
#endif
const char *NetCAStatus(void);
const char *NetCASource(int fallback);

#endif
