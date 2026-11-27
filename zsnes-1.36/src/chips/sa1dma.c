#include <stdint.h>
#include <string.h>

extern unsigned int SA1DMASource, SA1DMADest, SA1DMACount, SA1DMAInfo, SA1DMAChar, CartROMCapacity;
extern unsigned char IRAM[], *SA1RAMArea, *romdata;
extern unsigned char SA1Status, BWShift;
extern uintptr_t snesmmap[], snesmap2[], CurBWPtr, SA1BWPtr, SNSBWPtr;

static unsigned char dma_rom_byte(unsigned int address)
{
    uintptr_t *map = (address & 0x8000) ? snesmmap : snesmap2;
    uintptr_t mapped = map[(address >> 16) & 255] + (address & 65535);
    uintptr_t offset = mapped - (uintptr_t)romdata;
    return offset < CartROMCapacity ? romdata[offset] : 0xff;
}

static uintptr_t bw_window(uintptr_t mapped, uintptr_t base, unsigned int size)
{
    return mapped - base <= 0x40000 - size ? mapped : base;
}

void RestoreSA1BW(void)
{
    uintptr_t bwram = (uintptr_t)SA1RAMArea;
    uintptr_t linear = bwram - 0x6000;
    if (BWShift > 2) BWShift = 0;
    SNSBWPtr = bw_window(SNSBWPtr, linear, 0x2000);
    SA1BWPtr = bw_window(SA1BWPtr, BWShift ? bwram : linear, 0x2000 >> BWShift);
    if (CurBWPtr != SNSBWPtr && CurBWPtr != SA1BWPtr)
        CurBWPtr = SA1Status ? SA1BWPtr : SNSBWPtr;
}

void CopySA1DMA(void)
{
    unsigned int i;
    for (i = 0; i < (SA1DMACount & 65535); ++i) {
        unsigned int src = SA1DMASource + i, dst = SA1DMADest + i;
        unsigned char value;
        if (SA1DMAInfo & 1) value = SA1RAMArea[src & 0x3ffff];
        else if (SA1DMAInfo & 2) value = IRAM[src & 0x7ff];
        else value = dma_rom_byte(src);
        if (SA1DMAInfo & 4) SA1RAMArea[dst & 0x3ffff] = value;
        else IRAM[dst & 0x7ff] = value;
    }
}

void ConvertSA1Tiles(void)
{
    /* Keep the planar work buffer independent of the cartridge image and BW-RAM. */
    unsigned char tiles[32 * 10 * 32];
    unsigned int planes, tx, ty, x, y, p, i, length;
    if (SA1DMAChar & 1) planes = 4;
    else if (SA1DMAChar & 2) planes = 2;
    else return;
    length = 10 * 32 * 8 * planes;
    memset(tiles, 0, length);
    for (ty = 0; ty < 10; ++ty) for (tx = 0; tx < 32; ++tx) {
        unsigned char *tile = tiles + (ty * 32 + tx) * 8 * planes;
        for (y = 0; y < 8; ++y) for (x = 0; x < 8; ++x) {
            unsigned int bit = ((ty * 8 + y) * 256 + tx * 8 + x) * planes;
            unsigned int pixel = SA1RAMArea[(SA1DMASource + bit / 8) & 0x3ffff] >> (bit & 7);
            for (p = 0; p < planes; ++p)
                if (pixel & (1u << p)) tile[(p / 2) * 16 + y * 2 + (p & 1)] |= (0x80 >> x);
        }
    }
    for (i = 0; i < length; ++i) SA1RAMArea[(SA1DMASource + i) & 0x3ffff] = tiles[i];
}
