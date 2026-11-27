/* Exercise the release helpers with ordinary cartridge operations and frames. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned SA1DMASource, SA1DMADest, SA1DMACount, SA1DMAInfo, SA1DMAChar;
unsigned char IRAM[2048], bwram[262144], cart[32768];
unsigned CartROMCapacity = sizeof(cart);
unsigned char *SA1RAMArea = bwram, *romdata = cart;
uintptr_t snesmmap[256], snesmap2[256], CurBWPtr, SA1BWPtr, SNSBWPtr;
unsigned char SA1Status, BWShift;
unsigned char screen[288 * 224], clean[sizeof(screen)], *vidbuffer = screen;
char NetPlayNoMore, GUIEffect;
unsigned char SantaMode, AprilMode;
int SeasonalFlags(void);
void CopySA1DMA(void), ConvertSA1Tiles(void), RestoreSA1BW(void);
void DrawBurn(void), DrawSmoke(void), DrawWater(void);

static void dma_wraps_memory_without_reading_past_the_rom(void)
{
    SA1DMAInfo = 0;
    snesmmap[0xcf] = (uintptr_t)cart - 0x8000;
    snesmap2[0xd0] = (uintptr_t)cart + sizeof(cart);
    SA1DMASource = 0xcfffff;
    SA1DMADest = sizeof(IRAM) - 1;
    SA1DMACount = 2;
    CopySA1DMA();
    assert(IRAM[sizeof(IRAM) - 1] == cart[sizeof(cart) - 1]);
    assert(IRAM[0] == 0xff);
    snesmap2[0xd0] = (uintptr_t)cart + 0x20;
    CopySA1DMA();
    assert(IRAM[0] == cart[0x20]);

    SA1DMAInfo = 2 | 4;
    SA1DMASource = sizeof(IRAM) - 1;
    SA1DMADest = sizeof(bwram) - 1;
    CopySA1DMA();
    assert(bwram[sizeof(bwram) - 1] == IRAM[sizeof(IRAM) - 1]);
    assert(bwram[0] == IRAM[0]);
}

static void saved_bwram_windows_stay_inside_their_backing_store(void)
{
    uintptr_t ram = (uintptr_t)bwram;
    uintptr_t linear = ram - 0x6000;
    SNSBWPtr = linear + 0x3e000;
    SA1BWPtr = ram + 0x3f800;
    BWShift = 2;
    SA1Status = 1;
    CurBWPtr = SA1BWPtr;
    RestoreSA1BW();
    assert(SNSBWPtr == linear + 0x3e000 && SA1BWPtr == ram + 0x3f800 && CurBWPtr == SA1BWPtr);
    SNSBWPtr = linear - 1;
    SA1BWPtr++;
    CurBWPtr = (uintptr_t)cart;
    RestoreSA1BW();
    assert(SNSBWPtr == linear && SA1BWPtr == ram && CurBWPtr == SA1BWPtr);
    BWShift = 255;
    RestoreSA1BW();
    assert(BWShift == 0 && CurBWPtr == SA1BWPtr);
}

static void effect(void (*draw)(void))
{
    int frame;
    memcpy(screen, clean, sizeof(screen));
    for (frame = 0; frame < 90; ++frame) draw();
    assert(memcmp(clean, screen, sizeof(screen)));
}

static void set_holiday_environment(const char *name, const char *value)
{
#ifdef _WIN32
    int result = _putenv_s(name, value);
#else
    int result = setenv(name, value, 1);
#endif
    if (result != 0) {
        fprintf(stderr, "Could not set %s\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    unsigned i;
    set_holiday_environment("ZSNES_APRIL_FOOLS", "off");
    set_holiday_environment("ZSNES_SANTA", "on");
    assert(SeasonalFlags() == 1);
    set_holiday_environment("ZSNES_APRIL_FOOLS", "on");
    set_holiday_environment("ZSNES_SANTA", "off");
    assert(SeasonalFlags() == 2);
    SantaMode = 1;
    AprilMode = 2;
    assert(SeasonalFlags() == 1);
    for (i = 0; i < sizeof(cart); ++i) cart[i] = (unsigned char)(i * 5);
    snesmmap[0x80] = (uintptr_t)cart - 0x8000;
    SA1DMASource = 0x808020;
    SA1DMADest = 16;
    SA1DMACount = 512;
    CopySA1DMA();
    assert(!memcmp(IRAM + 16, cart + 32, 512));
    SA1DMAInfo = 2 | 4;
    SA1DMASource = 16;
    SA1DMADest = 0x20400;
    CopySA1DMA();
    assert(!memcmp(bwram + 0x20400, cart + 32, 512));
    for (i = 1; i <= 2; ++i) {
        SA1DMASource = 0x8000;
        SA1DMAChar = i;
        memset(bwram + 0x8000, 0, 10240);
        bwram[0x8000] = 1;
        ConvertSA1Tiles();
        assert(bwram[0x8000] == 0x80 && bwram[0x8001] == 0);
    }
    dma_wraps_memory_without_reading_past_the_rom();
    saved_bwram_windows_stay_inside_their_backing_store();
    for (i = 0; i < sizeof(clean); ++i) clean[i] = (unsigned char)(i % 32);
    GUIEffect = 2;
    effect(DrawWater);
    GUIEffect = 3;
    effect(DrawWater);
    effect(DrawSmoke);
    effect(DrawBurn);
    puts("Passed cartridge DMA, planar tile conversion, BW-RAM state bounds, holiday overrides, both water effects, smoke and fire.");
    return 0;
}
