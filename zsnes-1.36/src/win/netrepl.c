// Opt-in controller replay for the Windows netplay integration test.
// Each little-endian SNES button word describes the first physical pad
// at one network input tick. The normal keyboard mapping and encoder follow.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char pressed[];
extern unsigned int pl1Bk, pl1Yk, pl1selk, pl1startk, pl1upk, pl1downk;
extern unsigned int pl1leftk, pl1rightk, pl1Ak, pl1Xk, pl1Lk, pl1Rk;

unsigned char NetReplayPlayers = 3;
const char *NetReplayRoom, *NetReplayDelay;
#ifdef ZSNES_138N
unsigned char NetReplayManualStart, NetReplayOfferRom;
#endif
unsigned char NetReplayZip, NetReplayMovie, NetReplayMacro;
unsigned char NetReplayCheckVideo, NetReplayPlayback;
static const char *playback_dump;
unsigned char NetReplayActive;
unsigned char NetReplaySave, NetReplayMenu;
static int menu_at_eof;
unsigned char NetReplayLatency;
unsigned char NetReplayNoRollback;
unsigned char NetReplaySramCommand;
extern unsigned int TCPIPPortNum;
static FILE *replay;
#ifdef ZSNES_W32S
extern void W32sTrace(const char *, ...);
#endif

void InitNetReplay(void)
{
    const char *path = getenv("ZSNES_NETPLAY_TEST_INPUT");
    const char *port = getenv("ZSNES_NETPLAY_TEST_PORT");
    const char *latency = getenv("ZSNES_NETPLAY_TEST_LATENCY");
    const char *sram = getenv("ZSNES_NETPLAY_TEST_SRAM");
    playback_dump = getenv("ZSNES_NETPLAY_TEST_PLAYBACK");
    NetReplayPlayback = playback_dump && *playback_dump;
    NetReplayZip = getenv("ZSNES_NETPLAY_TEST_ZIP") != NULL;
    if (port && atoi(port) > 0 && atoi(port) <= 65535)
        TCPIPPortNum = atoi(port);
    if (path && *path) {
        const char *players = getenv("ZSNES_NETPLAY_TEST_PLAYERS");
        NetReplayRoom = getenv("ZSNES_NETPLAY_TEST_ROOM");
        NetReplayDelay = getenv("ZSNES_NETPLAY_TEST_PERSONAL");
#ifdef ZSNES_138N
        NetReplayManualStart = getenv("ZSNES_NETPLAY_TEST_MANUAL_START") != NULL;
        NetReplayOfferRom = getenv("ZSNES_NETPLAY_TEST_OFFER_ROM") != NULL;
        { extern unsigned char RomTransfer;
          if (getenv("ZSNES_NETPLAY_TEST_CART")) RomTransfer=1; }
#endif
        if (NetReplayRoom && strlen(NetReplayRoom)>64) NetReplayRoom=NULL;
        if (NetReplayDelay && strlen(NetReplayDelay)>16) NetReplayDelay=NULL;
        if (players && atoi(players) >= 1 && atoi(players) <= 5) NetReplayPlayers = (unsigned char)atoi(players);
        NetReplayCheckVideo = getenv("ZSNES_NETPLAY_TEST_VIDEO") != NULL;
        NetReplayMacro = getenv("ZSNES_NETPLAY_TEST_MACRO") != NULL;
        NetReplayMovie = getenv("ZSNES_NETPLAY_TEST_MOVIE") != NULL;
        menu_at_eof = getenv("ZSNES_NETPLAY_TEST_MENU") != NULL;
        replay = fopen(path, "rb");
        NetReplayActive = replay != NULL;
#ifdef ZSNES_W32S
        W32sTrace("netplay test: input %s %s, %u players", path, replay ? "opened" : "not found", NetReplayPlayers);
#endif
        NetReplayNoRollback = getenv("ZSNES_NETPLAY_TEST_NO_ROLLBACK") != NULL;
        if (sram && (*sram == 'R' || *sram == 'N'))
            NetReplaySramCommand = *sram == 'R' ? 42 : 50;
        if (latency && atoi(latency) >= 1 && atoi(latency) <= 19)
            NetReplayLatency = (unsigned char)atoi(latency);
    }
}

void FinishPlaybackTest(void)
{
    extern unsigned char *wramdata;
    FILE *out;
    if (NetReplayPlayback != 2) return;
    NetReplayPlayback = 0;
    out = fopen(playback_dump, "wb");
    if (out) {
        fwrite(wramdata, 1, 65536, out);
        fclose(out);
    }
}

void PollNetReplay(void)
{
    static const unsigned int *const keys[] = {
        &pl1Bk, &pl1Yk, &pl1selk, &pl1startk, &pl1upk, &pl1downk,
        &pl1leftk, &pl1rightk, &pl1Ak, &pl1Xk, &pl1Lk, &pl1Rk
    };
    unsigned short buttons = 0;
    unsigned int i;
#ifdef ZSNES_W32S
    static unsigned int polls;
#endif
    if (fread(&buttons, sizeof(buttons), 1, replay) != 1) {
        NetReplayMenu = menu_at_eof && feof(replay);
        NetReplaySave = !menu_at_eof && feof(replay);
        fclose(replay);
        NetReplayActive = 0;
    }
#ifdef ZSNES_W32S
    if (polls++ < 300 && (buttons || polls < 3 || !NetReplayActive)) W32sTrace("netplay test: tick %u buttons %04X%s", polls, buttons, NetReplayActive ? "" : " (end)");
#endif
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        unsigned int key = *keys[i];
        if (key && key < 448) pressed[key] = (buttons & (0x8000u >> i)) != 0;
    }
}
