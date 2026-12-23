/* Gravis Ultrasound and Windows Sound System output for the DOS port.

   Both run without card interrupts. dos/sndcard.c calls space() and
   write() once per emulated frame.

   GUS: two looping 16-bit voices play an interleaved stereo ring in GUS
   DRAM. The left voice starts at sample 0 and the right at sample 1, and
   both step two samples per output tick, as in Mpxplay's GUS driver
   (itself based on Open Cubic Player). New frames go to a conventional
   memory buffer and reach DRAM by one ISA DMA upload per frame.

   WSS: the codec plays an auto-initialized ISA DMA ring in conventional
   memory. The play position comes from the DMA controller's count. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pc.h>
#include <sys/movedata.h>
#include "sndcard.h"

/* --------------------------------------------------------------------- */
/* Gravis Ultrasound */

#define GUS_RING 4096                   /* frames in DRAM (16 KiB) */
#define GUS_STAGE 2048                  /* frames per DMA upload */
#define GUS_AHEAD 512                   /* frames queued before playing */
#define GUS_GUARD 64

static unsigned gus_port, gus_dma, gus_dma2, gus_irq, gus_irq2, gus_voices, gus_rate;
static snddosmem gus_stage;
static unsigned gus_wp, gus_pending, gus_busy;

static void gus_out8(unsigned reg, unsigned value)
{
  outportb(gus_port + 0x103, reg);
  outportb(gus_port + 0x105, value);
}

static void gus_out16(unsigned reg, unsigned value)
{
  outportb(gus_port + 0x103, reg);
  outportw(gus_port + 0x104, value);
}

static unsigned gus_in8(unsigned reg)
{
  outportb(gus_port + 0x103, reg);
  return inportb(gus_port + 0x105);
}

static unsigned gus_in16(unsigned reg)
{
  outportb(gus_port + 0x103, reg);
  return inportw(gus_port + 0x104);
}

static void gus_delay(void)
{
  int i;
  for (i = 0; i < 8; i++) inportb(gus_port + 0x107);
}

/* Voice control writes are repeated after a delay on the GF1. */
static void gus_out8d(unsigned reg, unsigned value)
{
  gus_out8(reg, value);
  gus_delay();
  outportb(gus_port + 0x105, value);
}

static unsigned gus_peek(unsigned long addr)
{
  gus_out16(0x43, addr & 0xFFFF);
  gus_out8(0x44, addr >> 16);
  return inportb(gus_port + 0x107);
}

static void gus_poke(unsigned long addr, unsigned value)
{
  gus_out16(0x43, addr & 0xFFFF);
  gus_out8(0x44, addr >> 16);
  outportb(gus_port + 0x107, value);
}

static void gus_reset(void)
{
  int i;
  gus_out8(0x4C, 0);
  for (i = 0; i < 10; i++) gus_delay();
  gus_out8(0x4C, 1);
  for (i = 0; i < 10; i++) gus_delay();
}

static int gus_detect(void)
{
  unsigned a, b, ok;
  gus_reset();
  a = gus_peek(0);
  b = gus_peek(1);
  gus_poke(0, 0xAA);
  gus_poke(1, 0x55);
  ok = gus_peek(0) == 0xAA;
  gus_poke(0, a);
  gus_poke(1, b);
  return ok;
}

/* Voice addresses are in 16-bit samples for 16-bit voices. */
static void gus_setaddr(unsigned reg, unsigned long addr)
{
  gus_out16(reg, (addr >> 7) & 0x1FFF);
  gus_out16(reg + 1, (addr << 9) & 0xFFFF);
}

static unsigned long gus_getaddr(void)
{
  unsigned long hi = gus_in16(0x8A), lo = gus_in16(0x8B);
  return (((hi << 16) | lo) & 0x1FFFFFFF) >> 9;
}

static void gus_init(unsigned voices)
{
  static const unsigned char irqs[16] = {0,0,1,3,0,2,0,4,0,1,0,5,6,0,0,7};
  static const unsigned char dmas[8] = {0,1,0,2,0,3,4,5};
  unsigned char l1, l2;
  int i;
  gus_reset();
  gus_out8(0x41, 0);
  gus_out8(0x45, 0);
  gus_out8(0x49, 0);
  gus_out8(0x0E, (voices - 1) | 0xC0);
  inportb(gus_port + 6);
  gus_in8(0x41);
  gus_in8(0x49);
  gus_in8(0x8F);
  for (i = 0; i < 32; i++) {
    outportb(gus_port + 0x102, i);
    gus_out16(0x09, 0);
    gus_out8d(0x00, 3);
    gus_out8d(0x0D, 3);
    gus_setaddr(0x0A, 0);
    gus_delay();
  }
  inportb(gus_port + 6);
  gus_in8(0x41);
  gus_in8(0x49);
  gus_in8(0x8F);
  /* Run with the DAC enabled and GF1 interrupts off. */
  gus_out8(0x4C, 0x03);

  /* IRQ and DMA latches, so uploads use the configured channel. */
  l1 = irqs[gus_irq & 15] | (gus_irq == gus_irq2 ? 0x40 : irqs[gus_irq2 & 15] << 3);
  l2 = dmas[gus_dma & 7] | (gus_dma == gus_dma2 ? 0x40 : dmas[gus_dma2 & 7] << 3);
  outportb(gus_port + 0x0F, 5);
  outportb(gus_port, 0x0B);
  outportb(gus_port + 0x0B, 0);
  outportb(gus_port + 0x0F, 0);
  outportb(gus_port, 0x0B);
  outportb(gus_port + 0x0B, l2 | 0x80);
  outportb(gus_port, 0x4B);
  outportb(gus_port + 0x0B, l1);
  outportb(gus_port, 0x0B);
  outportb(gus_port + 0x0B, l2);
  outportb(gus_port, 0x4B);
  outportb(gus_port + 0x0B, l1);
  outportb(gus_port, 0x08);           /* line out on, latches enabled */
}

static int gus_dma_done(void)
{
  if (!gus_busy) return 1;
  if (SndIsaDmaRemaining(gus_dma, gus_busy)) return 0;
  gus_busy = 0;
  return 1;
}

/* DMA from the staging buffer to DRAM byte address dest. */
static void gus_upload(unsigned long dest, unsigned bytes)
{
  unsigned long a = dest >> 4;
  if (gus_dma >= 4) a >>= 1;
  gus_in8(0x41);
  gus_out8(0x41, 0);
  SndIsaDmaStart(gus_dma, gus_stage.phys, bytes, 0);
  gus_out16(0x42, a);
  /* Write to DRAM, 16-bit data, no MSB inversion, start. */
  gus_out8(0x41, (gus_dma >= 4 ? 0x04 : 0) | 0x40 | 0x01);
  gus_busy = bytes;
}

static void gus_wait(void)
{
  long n;
  for (n = 0; n < 2000000 && !gus_dma_done(); n++);
  gus_busy = 0;
}

/* Probes for GF1 DRAM at port (sound configuration dialog). */
int SndGusProbe(unsigned port)
{
  gus_port = port;
  return gus_detect();
}

static int gus_open(int quiet)
{
  const char *env = SndGusSettings();
  unsigned port = 0, dma = 0, dma2 = 0, irq = 0, irq2 = 0;
  if (!env || sscanf(env, "%x,%u,%u,%u,%u", &port, &dma, &dma2, &irq, &irq2) < 4) {
    if (!quiet) printf("Set ULTRASND=port,dma,dma2,irq,irq2 for the Gravis Ultrasound.\n");
    return 0;
  }
  if (dma > 7 || dma == 4) return 0;
  gus_port = port;
  gus_dma = dma;
  gus_dma2 = dma2;
  gus_irq = irq;
  gus_irq2 = irq2 ? irq2 : irq;
  if (!gus_detect()) return 0;
  if (!SndDosAlloc(&gus_stage, GUS_STAGE * 4, gus_dma >= 4 ? 0x20000 : 0x10000)) return 0;
  if (!quiet) printf("Gravis Ultrasound at %Xh, DMA %u\n", gus_port, gus_dma);
  return 1;
}

static void gus_close(void)
{
  gus_reset();
  SndDosFree(&gus_stage);
}

/* The GF1 plays 617400/voices Hz with 14 to 32 active voices: 44100 Hz
   down to 19293 Hz. Lower and higher rates are resampled. */
static unsigned gus_setrate(unsigned rate)
{
  unsigned voices = (617400 + rate / 2) / rate;
  if (voices < 14) voices = 14;
  if (voices > 32) voices = 32;
  gus_voices = voices;
  gus_rate = 617400 / voices;
  return gus_rate;
}

static void gus_voice(int voice, unsigned long start, unsigned pan)
{
  outportb(gus_port + 0x102, voice);
  gus_out8d(0x00, 3);
  gus_setaddr(0x02, 0);
  gus_setaddr(0x04, GUS_RING * 2);
  gus_setaddr(0x0A, start);
  gus_out16(0x01, 2048);              /* two samples per tick */
  gus_out8(0x0C, pan);
  gus_out16(0x09, 0xF000);
  gus_out8d(0x0D, 3);
}

static void gus_start(void)
{
  unsigned i;
  gus_init(gus_voices);
  /* Clear the ring. */
  {
    static const char zero[256];
    for (i = 0; i < GUS_STAGE * 4; i += sizeof(zero))
      dosmemput(zero, sizeof(zero), gus_stage.linear + i);
  }
  for (i = 0; i < GUS_RING; i += GUS_STAGE) {
    gus_upload((unsigned long)i * 4, GUS_STAGE * 4);
    gus_wait();
  }
  gus_voice(0, 0, 0);
  gus_voice(1, 1, 15);
  outportb(gus_port + 0x102, 0);
  gus_out8(0x00, 0x0C);
  outportb(gus_port + 0x102, 1);
  gus_out8(0x00, 0x0C);
  gus_wp = GUS_AHEAD;
  gus_pending = 0;
}

static void gus_stop(void)
{
  int i;
  gus_wait();
  for (i = 0; i < 2; i++) {
    outportb(gus_port + 0x102, i);
    gus_out16(0x09, 0);
    gus_out8d(0x00, 3);
  }
  gus_out8(0x41, 0);
  SndIsaDmaStop(gus_dma);
}

static unsigned gus_position(void)
{
  unsigned long a, b;
  int tries;
  outportb(gus_port + 0x102, 0);
  a = gus_getaddr();
  for (tries = 0; tries < 8; tries++) {
    b = gus_getaddr();
    if ((a > b ? a - b : b - a) < 0x40) break;
    a = b;
  }
  return (b >> 1) % GUS_RING;
}

static unsigned gus_space(void)
{
  unsigned pos, free;
  if (!gus_dma_done()) return 0;
  pos = gus_position();
  free = (pos + GUS_RING - gus_wp) % GUS_RING;
  free = free > GUS_GUARD ? free - GUS_GUARD : 0;
  /* One contiguous upload per frame. */
  if (free > GUS_RING - gus_wp) free = GUS_RING - gus_wp;
  if (free > GUS_STAGE) free = GUS_STAGE;
  return free;
}

static void gus_write(const short *pcm, unsigned frames)
{
  dosmemput(pcm, frames * 4, gus_stage.linear + gus_pending * 4);
  gus_pending += frames;
}

static void gus_flush(void)
{
  if (!gus_pending) return;
  gus_upload((unsigned long)gus_wp * 4, gus_pending * 4);
  gus_wp = (gus_wp + gus_pending) % GUS_RING;
  gus_pending = 0;
}

const sndbackend SndGUS = {
  "GRAVIS ULTRASOUND", gus_open, gus_close, gus_setrate, gus_start, gus_stop,
  gus_space, gus_write, gus_flush, NULL
};

/* --------------------------------------------------------------------- */
/* Windows Sound System (AD1848, CS4231 and compatibles) */

#define WSS_RING 4096                   /* frames (16 KiB) */
#define WSS_GUARD 64

static unsigned wss_port, wss_dma, wss_format, wss_rate, wss_wp;
static snddosmem wss_ring;
static const char wss_name[] = "WINDOWS SOUND SYSTEM";

static void wss_wait_init(void)
{
  long n;
  for (n = 0; n < 100000 && (inportb(wss_port + 4) & 0x80); n++);
}

static void wss_write_reg(unsigned reg, unsigned value)
{
  wss_wait_init();
  outportb(wss_port + 4, reg);
  outportb(wss_port + 5, value);
}

static unsigned wss_read_reg(unsigned reg)
{
  wss_wait_init();
  outportb(wss_port + 4, reg);
  return inportb(wss_port + 5);
}

int SndWssProbe(unsigned port)
{
  unsigned a, b;
  wss_port = port;
  if (inportb(port + 4) == 0xFF) return 0;
  wss_wait_init();
  if (inportb(port + 4) & 0x80) return 0;
  /* Register 12 carries the codec revision in its low nibble. */
  a = wss_read_reg(0x0C) & 0x0F;
  if (a == 0 || a == 0x0F) return 0;
  /* Left DAC attenuation reads back what was written. */
  b = wss_read_reg(0x06);
  wss_write_reg(0x06, 0x15);
  a = wss_read_reg(0x06) & 0x3F;
  wss_write_reg(0x06, b);
  return a == 0x15;
}

/* Programs format and DMA, without enabling playback. */
static void wss_program(void)
{
  long n;
  wss_write_reg(0x40 | 0x08, wss_format);
  wss_write_reg(0x40 | 0x08, wss_format);
  inportb(wss_port + 5);
  wss_write_reg(0x40 | 0x09, 0x04 | 0x08);    /* single DMA, autocalibrate */
  wss_wait_init();
  outportb(wss_port + 4, 0x00);                /* leave mode change */
  wss_wait_init();
  outportb(wss_port + 4, 0x0B);
  for (n = 0; n < 200000 && (inportb(wss_port + 5) & 0x20); n++);
  wss_write_reg(0x0A, wss_read_reg(0x0A) & ~0x02);  /* no interrupts */
  wss_write_reg(0x0F, 0xFF);
  wss_write_reg(0x0E, 0x0F);
  outportb(wss_port + 6, 0);
}

static void wss_play(int on)
{
  wss_write_reg(0x09, 0x04 | (on ? 1 : 0));
}

/* Finds the DMA channel by starting playback and watching the count. */
static int wss_find_dma(int dma)
{
  static const int channels[3] = {0, 1, 3};
  int i;
  if (dma >= 0) {
    wss_dma = dma;
    return 1;
  }
  wss_format = 0x40 | 0x10 | 0x0C;  /* 48 kHz, stereo, 16-bit */
  wss_program();
  for (i = 0; i < 3; i++) {
    unsigned before, after;
    long n;
    wss_dma = channels[i];
    SndIsaDmaStart(wss_dma, wss_ring.phys, wss_ring.bytes, 1);
    wss_play(1);
    before = SndIsaDmaRemaining(wss_dma, wss_ring.bytes);
    for (n = 0; n < 400; n++) inportb(0x80);
    after = SndIsaDmaRemaining(wss_dma, wss_ring.bytes);
    for (n = 0; n < 200000 && after == before; n++)
      after = SndIsaDmaRemaining(wss_dma, wss_ring.bytes);
    wss_play(0);
    SndIsaDmaStop(wss_dma);
    if (after != before) return 1;
  }
  return 0;
}

extern unsigned char NOptNoSoundDetect;

/* Finds the codec (or uses WSSConfig) and its DMA channel. On return
   *port and *dma hold what was found, for the configuration dialog. */
int SndWssDetect(unsigned *port, int *dma)
{
  static const unsigned ports[4] = {0x530, 0x604, 0xE80, 0xF40};
  int i, found;
  if (*port) {
    if (!SndWssProbe(*port)) return 0;
  } else {
    for (i = 0; i < 4 && !SndWssProbe(ports[i]); i++);
    if (i == 4) return 0;
    *port = ports[i];
  }
  if (!SndDosAlloc(&wss_ring, WSS_RING * 4, 0x10000)) return 0;
  found = wss_find_dma(*dma);
  *dma = wss_dma;
  SndDosFree(&wss_ring);
  return found;
}

static int wss_open(int quiet)
{
  unsigned port = 0;
  int dma = -1;
  SndWssSettings(&port, &dma);
  /* ZSNES-N options: Don't Autodetect Sound. Without WSSConfig, the usual codec address and
     DMA channel instead of a search (the DETECT button still searches). */
  if (NOptNoSoundDetect) {
    if (!port) port = 0x530;
    if (dma < 0) dma = 1;
  }
  if (!SndWssDetect(&port, &dma)) return 0;
  if (!SndDosAlloc(&wss_ring, WSS_RING * 4, 0x10000)) return 0;
  if (!quiet) printf("Windows Sound System codec at %Xh, DMA %u\n", wss_port, wss_dma);
  return 1;
}

static void wss_close(void)
{
  SndDosFree(&wss_ring);
}

/* Every ZSNES rate is in the codec's table, which uses two crystals. */
static unsigned wss_setrate(unsigned rate)
{
  static const unsigned rates[16] = {8000, 5513, 16000, 11025, 27429, 18900, 32000,
                                     22050, 0, 37800, 0, 44100, 48000, 33075, 9600, 6615};
  unsigned i, best = 0, bestdiff = ~0u;
  for (i = 0; i < 16; i++) {
    unsigned d;
    if (!rates[i]) continue;
    d = rates[i] > rate ? rates[i] - rate : rate - rates[i];
    if (d < bestdiff) {
      bestdiff = d;
      best = i;
    }
  }
  wss_format = 0x40 | 0x10 | best;
  wss_rate = rates[best];
  return wss_rate;
}

static void wss_start(void)
{
  static const char zero[256];
  unsigned i;
  for (i = 0; i < wss_ring.bytes; i += sizeof(zero))
    dosmemput(zero, sizeof(zero), wss_ring.linear + i);
  wss_program();
  wss_write_reg(0x06, 0x00);
  wss_write_reg(0x07, 0x00);
  SndIsaDmaStart(wss_dma, wss_ring.phys, wss_ring.bytes, 1);
  wss_wp = WSS_RING / 4;
  wss_play(1);
}

static void wss_stop(void)
{
  wss_play(0);
  wss_write_reg(0x06, 0x80);
  wss_write_reg(0x07, 0x80);
  SndIsaDmaStop(wss_dma);
}

static unsigned wss_space(void)
{
  unsigned left = SndIsaDmaRemaining(wss_dma, wss_ring.bytes);
  unsigned pos = ((wss_ring.bytes - left) / 4) % WSS_RING;
  unsigned free = (pos + WSS_RING - wss_wp) % WSS_RING;
  return free > WSS_GUARD ? free - WSS_GUARD : 0;
}

static void wss_write(const short *pcm, unsigned frames)
{
  unsigned first = WSS_RING - wss_wp;
  if (first > frames) first = frames;
  dosmemput(pcm, first * 4, wss_ring.linear + wss_wp * 4);
  if (frames > first) dosmemput(pcm + first * 2, (frames - first) * 4, wss_ring.linear);
  wss_wp = (wss_wp + frames) % WSS_RING;
}

const sndbackend SndWSS = {
  wss_name, wss_open, wss_close, wss_setrate, wss_start, wss_stop,
  wss_space, wss_write, NULL, NULL
};
