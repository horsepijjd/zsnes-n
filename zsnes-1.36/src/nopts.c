/* ZSNES-N options: Misc > About > MISC OPTIONS (the ZSNES-N OPTIONS window, gui/guiwindp.inc), saved
   in zsnes.cfg (zsnesw.cfg on Windows, zsnesl.cfg on Linux).

   NOptShowInternet, NOptShowModem, NOptShowIPX  which netplay kinds the NETPLAY menu lists
       (builds with the Internet, modem and IPX choice, MULTI_REMOTE in macros.mac). DOS shows
       all three, Windows and Linux only Internet, unless zsnes.cfg says otherwise.
   NOptNoDirectX      Windows: start with the WinG/GDI/waveOut front end even when DirectX is
       there (win32s/w32sdisp.cpp reads the line from zsnesw.cfg itself, before the configuration is loaded).
   NOptNoSoundDetect  DOS: no sound card detection at start-up or when a sound device is chosen
       (the DETECT button still detects).
   NOptPadMode        Joypad1 GUI control (Misc > GUI Opns > Use Joypad1, gui/guipad.inc): the mode
       it starts in, 0 disabled, 1 navigation, 2 mouse. Select still cycles the modes.
   NOptPadNavNoKeys, NOptPadMouseNoKeys  GUI keyboard input off when Joypad1 enters navigation or
       mouse mode (at start-up, when Use Joypad1 is ticked, and on Select). Start still toggles it.
       The defaults are the 1.39N1 behavior: navigation keeps the keyboard, mouse turns it off.

   cfgload.asm passes every "KEY = VALUE" line of zsnes.cfg to NOptConfigLine (both upper-cased)
   and writes NOptCfgText, which NOptCfgBuild fills, where the template has %^. */
#include <stdio.h>
#include <string.h>

#ifdef __MSDOS__
#define REMOTE_DEFAULT 1
#else
#define REMOTE_DEFAULT 0
#endif

unsigned char NOptShowInternet = 1, NOptShowModem = REMOTE_DEFAULT, NOptShowIPX = REMOTE_DEFAULT;
unsigned char NOptNoDirectX, NOptNoSoundDetect;
unsigned char NOptPadMode = 1, NOptPadNavNoKeys = 0, NOptPadMouseNoKeys = 1;
/* Linux: the DOSBox IPXNET server for IPX netplay when the kernel has no IPX (linux/lnxnet.c). */
char NOptIPXNetServer[64];
char NOptCfgText[2048];

static const struct { const char *key; unsigned char *value; char highest; } options[] = {
    {"SHOWINTERNETNETPLAY", &NOptShowInternet, '1'},
    {"SHOWMODEMNETPLAY", &NOptShowModem, '1'},
    {"SHOWIPXNETPLAY", &NOptShowIPX, '1'},
#ifdef __WIN32__
    {"NODIRECTX", &NOptNoDirectX, '1'},
#endif
#ifdef __MSDOS__
    {"NOSOUNDAUTODETECT", &NOptNoSoundDetect, '1'},
#endif
    {"JOYPAD1MODE", &NOptPadMode, '2'},
    {"JOYPAD1NAVIGATIONNOKEYBOARD", &NOptPadNavNoKeys, '1'},
    {"JOYPAD1MOUSENOKEYBOARD", &NOptPadMouseNoKeys, '1'},
};

void NOptConfigLine(const char *key, int key_length, const char *value, int value_length)
{
    unsigned i;
#ifdef __LINUX__
    if (key_length == 12 && !memcmp(key, "IPXNETSERVER", 12)) {
        if (value_length >= (int)sizeof(NOptIPXNetServer)) value_length = sizeof(NOptIPXNetServer) - 1;
        memcpy(NOptIPXNetServer, value, value_length);
        NOptIPXNetServer[value_length] = 0;
        return;
    }
#endif
    if (value_length < 1 || value[0] < '0') return;
    for (i = 0; i < sizeof(options) / sizeof(options[0]); i++)
        if (key_length == (int)strlen(options[i].key) && !memcmp(key, options[i].key, key_length) &&
            value[0] <= options[i].highest)
            *options[i].value = (unsigned char)(value[0] - '0');
}

/* The NETPLAY menu of the builds that offer Internet, modem and IPX netplay (gui.asm): 14-byte
   entries (enabled flag, 12 characters, terminator) and MenuDat5 (row count - 1, then the row
   kinds: 3 first, 1 middle, 2 last or only). NOptNetMap gives the netplay kind of each row
   (0 Internet, 1 modem, 2 IPX). With none shown, the menu is ZSNES 1.51's: one greyed-out
   INTERNET row (enabled flag 2) that does nothing when chosen (NOptNetRows = 0). */
extern unsigned char GUINetPlayMenuData[], MenuDat5[];
unsigned char NOptNetRows = 3, NOptNetMap[3] = {0, 1, 2};

void NOptNetMenu(void)
{
    static const char names[3][13] = {"INTERNET    ", "MODEM       ", "IPX         "};
    const unsigned char show[3] = {NOptShowInternet, NOptShowModem, NOptShowIPX};
    unsigned char *entry = GUINetPlayMenuData;
    int rows = 0, i;
    for (i = 0; i < 3; i++) {
        if (!show[i]) continue;
        entry[0] = 1;
        memcpy(entry + 1, names[i], 12);
        entry[13] = 0;
        entry += 14;
        NOptNetMap[rows++] = (unsigned char)i;
    }
    NOptNetRows = (unsigned char)rows;
    if (!rows) {
        entry[0] = 2;
        memcpy(entry + 1, names[0], 12);
        entry[13] = 0;
        rows = 1;
    }
    MenuDat5[0] = (unsigned char)(rows - 1);
    if (rows == 1) {
        MenuDat5[1] = 2;
    } else {
        MenuDat5[1] = 3;
        for (i = 2; i < rows; i++) MenuDat5[i] = 1;
        MenuDat5[rows] = 2;
    }
    MenuDat5[rows + 1] = 0;
}

void NOptCfgBuild(void)
{
    char *p = NOptCfgText;
    p += sprintf(p, "; ZSNES-N options (Misc > About > Misc Options). 1 = Yes, 0 = No.\r\n"
                    "; Netplay kinds listed in the NETPLAY menu:\r\n\r\n"
                    "ShowInternetNetplay = %d\r\nShowModemNetplay = %d\r\nShowIPXNetplay = %d\r\n",
                 NOptShowInternet, NOptShowModem, NOptShowIPX);
#ifdef __WIN32__
    p += sprintf(p, "\r\n; Use GDI or WinG, waveOut and the Windows joystick API even when DirectX is there:\r\n\r\n"
                    "NoDirectX = %d\r\n", NOptNoDirectX);
#endif
#ifdef __LINUX__
    p += sprintf(p, "\r\n; IPX netplay: Linux removed kernel IPX in 4.18. Without it, ZSNES uses an IPXNET\r\n"
                    "; server (DOSBox IPXNET STARTSERVER), host or host:port, default port 213:\r\n\r\n"
                    "IPXNetServer = %s\r\n", NOptIPXNetServer);
#endif
#ifdef __MSDOS__
    p += sprintf(p, "\r\n; No sound card detection at start-up or when a sound device is chosen\r\n"
                    "; (the DETECT button in the sound device settings still detects):\r\n\r\n"
                    "NoSoundAutodetect = %d\r\n", NOptNoSoundDetect);
#endif
    p += sprintf(p, "\r\n; Joypad1 GUI control (Misc > GUI Opns > Use Joypad1): the mode it starts in\r\n"
                    "; (0 = disabled, 1 = navigation, 2 = mouse), and whether it turns GUI keyboard\r\n"
                    "; input off in navigation or mouse mode. Select and Start still change them.\r\n\r\n"
                    "Joypad1Mode = %d\r\nJoypad1NavigationNoKeyboard = %d\r\nJoypad1MouseNoKeyboard = %d\r\n",
                 NOptPadMode, NOptPadNavNoKeys, NOptPadMouseNoKeys);
}
