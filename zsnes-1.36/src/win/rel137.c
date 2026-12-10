#include <time.h>
#ifndef _WIN32
#include <strings.h>
#define _stricmp strcasecmp
#endif
#include <stdlib.h>
#include <string.h>

extern unsigned char SantaMode, AprilMode;

static int seasonal(const char *name, unsigned char mode, int automatic)
{
    const char *value;
    if (mode == 1 || mode == 2) return mode == 1;
    value = getenv(name);
    if (value && !_stricmp(value, "on")) return 1;
    if (value && !_stricmp(value, "off")) return 0;
    return automatic;
}

int SeasonalFlags(void)
{
    time_t clock = time(NULL);
    const struct tm *now = localtime(&clock);
    return seasonal("ZSNES_SANTA", SantaMode, now && now->tm_mon == 11 && now->tm_mday == 25)
        | (seasonal("ZSNES_APRIL_FOOLS", AprilMode, now && now->tm_mon == 3 && now->tm_mday == 1) << 1);
}

#ifdef __DJGPP__
int UpdateSeasonalTitle(void) { return SeasonalFlags(); }
#endif

