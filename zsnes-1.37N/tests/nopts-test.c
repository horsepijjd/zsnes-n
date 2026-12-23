/* Misc Options (zsnes-1.36/src/nopts.c) on the host: defaults, zsnes.cfg lines and the NETPLAY
   menu for every combination of shown netplay kinds. Built once per platform define by
   test-nopts.sh (__MSDOS__, __WIN32__ or __LINUX__). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned char GUINetPlayMenuData[3 * 14], MenuDat5[6];
#include "../../zsnes-1.36/src/nopts.c"

static int failures;
#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

/* What cfgload.asm passes for "Key = Value": both sides upper-cased, without the spaces. */
static void line(const char *text)
{
    char key[128], value[128];
    const char *equals = strchr(text, '=');
    int k = 0, v = 0;
    const char *p;
    if (!equals || *text == ';') return;
    for (p = text; p < equals; p++) if (*p != ' ') key[k++] = (char)toupper((unsigned char)*p);
    for (p = equals + 1; *p && *p != '\r' && *p != '\n'; p++) if (*p != ' ') value[v++] = (char)toupper((unsigned char)*p);
    NOptConfigLine(key, k, value, v);
}

static void config_text(const char *text)
{
    char copy[2048], *row;
    strcpy(copy, text);
    for (row = strtok(copy, "\r\n"); row; row = strtok(NULL, "\r\n")) line(row);
}

static int menu_row(int row, int flag, const char *name)
{
    const unsigned char *entry = GUINetPlayMenuData + row * 14;
    return entry[0] == flag && !memcmp(entry + 1, name, 12) && entry[13] == 0;
}

int main(void)
{
    static const char *names[3] = {"INTERNET    ", "MODEM       ", "IPX         "};
    int mask, i;

    /* Defaults: Internet only outside DOS; Joypad1 starts in navigation with the keyboard on,
       mouse mode turns the keyboard off (1.39N1 behavior). */
#ifdef __MSDOS__
    CHECK(NOptShowInternet == 1 && NOptShowModem == 1 && NOptShowIPX == 1);
#else
    CHECK(NOptShowInternet == 1 && NOptShowModem == 0 && NOptShowIPX == 0);
#endif
    CHECK(NOptPadMode == 1 && NOptPadNavNoKeys == 0 && NOptPadMouseNoKeys == 1);

    /* zsnes.cfg lines. */
    line("Joypad1Mode = 2");
    CHECK(NOptPadMode == 2);
    line("Joypad1Mode = 3");
    CHECK(NOptPadMode == 2);
    line("Joypad1Mode = 0");
    CHECK(NOptPadMode == 0);
    line("Joypad1NavigationNoKeyboard = 1");
    line("Joypad1MouseNoKeyboard = 0");
    CHECK(NOptPadNavNoKeys == 1 && NOptPadMouseNoKeys == 0);
    line("Joypad1MouseNoKeyboard = 2");
    CHECK(NOptPadMouseNoKeys == 0);
    line("ShowIPXNetplay = 2");
    line("ShowModemNetplay = x");
    CHECK(NOptShowIPX == REMOTE_DEFAULT && NOptShowModem == REMOTE_DEFAULT);

    /* The saved section reads back to the same values. */
    NOptPadMode = 2;
    NOptPadNavNoKeys = 1;
    NOptPadMouseNoKeys = 0;
    NOptShowInternet = 0;
    NOptCfgBuild();
    CHECK(strlen(NOptCfgText) < sizeof NOptCfgText - 64);
    CHECK(strstr(NOptCfgText, "Joypad1Mode = 2\r\n") != NULL);
    CHECK(strstr(NOptCfgText, "Joypad1NavigationNoKeyboard = 1\r\n") != NULL);
    CHECK(strstr(NOptCfgText, "Joypad1MouseNoKeyboard = 0\r\n") != NULL);
    CHECK(strstr(NOptCfgText, "Misc Options") != NULL);
    NOptPadMode = 1;
    NOptPadNavNoKeys = 0;
    NOptPadMouseNoKeys = 1;
    NOptShowInternet = 1;
    config_text(NOptCfgText);
    CHECK(NOptPadMode == 2 && NOptPadNavNoKeys == 1 && NOptPadMouseNoKeys == 0 && NOptShowInternet == 0);

    /* NETPLAY menu: the shown kinds in order, MenuDat5 = rows - 1 then 3 first, 1 middle, 2 last
       or only. None shown: ZSNES 1.51's menu, one greyed-out INTERNET row that does nothing. */
    for (mask = 0; mask < 8; mask++) {
        int rows = 0;
        NOptShowInternet = mask & 1;
        NOptShowModem = (mask >> 1) & 1;
        NOptShowIPX = (mask >> 2) & 1;
        memset(GUINetPlayMenuData, 0x55, sizeof GUINetPlayMenuData);
        memset(MenuDat5, 0x55, sizeof MenuDat5);
        NOptNetMenu();
        for (i = 0; i < 3; i++) {
            if (!(mask >> i & 1)) continue;
            CHECK(menu_row(rows, 1, names[i]));
            CHECK(NOptNetMap[rows] == i);
            rows++;
        }
        CHECK(NOptNetRows == rows);
        if (!rows) {
            CHECK(menu_row(0, 2, "INTERNET    "));
            CHECK(MenuDat5[0] == 0 && MenuDat5[1] == 2 && MenuDat5[2] == 0);
        } else if (rows == 1) {
            CHECK(MenuDat5[0] == 0 && MenuDat5[1] == 2 && MenuDat5[2] == 0);
        } else if (rows == 2) {
            CHECK(MenuDat5[0] == 1 && MenuDat5[1] == 3 && MenuDat5[2] == 2 && MenuDat5[3] == 0);
        } else {
            CHECK(MenuDat5[0] == 2 && MenuDat5[1] == 3 && MenuDat5[2] == 1 && MenuDat5[3] == 2 && MenuDat5[4] == 0);
        }
    }
    puts(failures ? "Misc Options checks failed" : "Misc Options checks passed");
    return failures != 0;
}
