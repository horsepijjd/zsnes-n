/* Test-only startup hook for Linux netplay tests. build-linux-test.sh links it
   into a separate executable; release builds never include it. It provides
   what the Windows loader does for /TCCN2 and the ZSNES_NETPLAY_TEST_*
   variables, which the SDL loader lacks:
     ZSNES_TEST_CONNECT  T or U (TCP or UDP client)
     ZSNES_TEST_NICK     nickname
     ZSNES_TEST_DIR      ROM directory
     ZSNES_TEST_HOST     server address */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char NetServer, NetChatFirst, NetQuitAfter, CmdLineNetPlay;
extern unsigned char NetNewNick[16], NetFilename[512], CmdLineTCPIPAddress[];
extern int UDPConfig;
extern void InitNetReplay(void);

#ifdef ZSNES_138N
#define ADDRESS_LIMIT 254
#else
#define ADDRESS_LIMIT 28
#endif

extern void __real_zstart(void);

/* Linked with -Wl,--wrap=zstart. main has made the assembly data writable by now. */
void __wrap_zstart(void)
{
    const char *mode = getenv("ZSNES_TEST_CONNECT");
    const char *nick = getenv("ZSNES_TEST_NICK");
    const char *dir = getenv("ZSNES_TEST_DIR");
    const char *host = getenv("ZSNES_TEST_HOST");
    InitNetReplay();
    if (mode && nick && dir && host) {
        UDPConfig = toupper((unsigned char)*mode) == 'U';
        NetServer = 2;
        NetChatFirst = 0;
        NetQuitAfter = 0;
        strncpy((char *)NetNewNick, nick, 10);
        NetNewNick[10] = 0;
        strncpy((char *)NetFilename, dir, 511);
        NetFilename[511] = 0;
        strncpy((char *)CmdLineTCPIPAddress, host, ADDRESS_LIMIT);
        CmdLineTCPIPAddress[ADDRESS_LIMIT] = 0;
        CmdLineNetPlay = 1;
    }
    __real_zstart();
}
