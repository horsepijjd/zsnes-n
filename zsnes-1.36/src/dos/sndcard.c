/* Sound output manager for the DOS port.

   The original DOS port drives a Sound Blaster from its DMA interrupt
   (cpu/dspproc.asm). The other devices are fed from the main loop instead:
   SoundProcess (dos/dosintrf.asm) calls DOSSndPump about 60 times per
   second, which renders DSP blocks with ProcessSoundBuffer and writes them
   to the selected backend. PCI cards play from their own DMA buffers. The
   PC speaker and LPT DAC are fed one sample per timer interrupt by
   SndPitHandler (dos/sndpit.asm), which also keeps the 60/50 Hz game timer
   running. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pc.h>
#include <dos.h>
#include <dpmi.h>
#include <go32.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include "sndcard.h"

/* Emulator state (assembly). */
extern unsigned char SoundDevice, SoundCardIndex, soundon, StereoSound;
extern unsigned char csounddisable, DSPDisable;
extern unsigned int SoundQuality, BufferSizeB, BufferSizeW;
extern int DSPBuffer[];
extern unsigned char DSPMem[];
extern char *Msgptr;
extern unsigned int MessageOn, MsgCount, KeyQuickExit;
extern unsigned char pressed[];
extern void getblaster(void);
extern unsigned char SBHDMA, vibracard, Force8b;

/* Settings (dos/sndcfg.c). */
extern unsigned SndCfgSerial;

/* PIT sample interrupt (dos/sndpit.asm). */
extern void SndPitHandler(void);
extern unsigned char SndPitMode, SndPitLast, SndPitRing[];
extern unsigned short SndPitPort;
extern volatile unsigned int SndPitRead, SndPitWrite, SndPitDivisor;
extern unsigned int SndPitFrame, SndPitBios;
extern int SndPciIrq;
extern unsigned long SndPciIrqs, SndPciIrqsMine;
#define SND_PIT_RING 8192

/* Frames per rendered DSP block. ProcessSoundBuffer needs a multiple of 4
   entries; 128 frames keep each block under DSPBuffer's 1280 entries. */
#define SND_BLOCK 128

static const unsigned snd_rates[7] = {8000, 11025, 22050, 44100, 16000, 32000, 48000};
static const sndbackend *const snd_backends[SND_DEVICES] = {
  NULL, &SndPCI, &SndSpeaker, &SndLPT, &SndGUS, &SndWSS
};

static const sndbackend *snd_active;
static int snd_device = -1, snd_ready, snd_running, snd_blaster_done;
/* snd_rate is the hardware rate, snd_render the rate ZSNES renders at.
   They differ when the card cannot play the selected rate within 0.5%. */
static unsigned snd_rate_req, snd_rate, snd_render;
static short snd_pcm[SND_BLOCK * 2];
/* Linear resampler: frame 0 is the last frame of the previous block. */
static short snd_in[(SND_BLOCK + 1) * 2];
static unsigned long snd_step, snd_phase;
static short snd_out[SND_BLOCK * 2];

/* ZSNES_SOUND_TEST_FRAMES=n exits after n emulated frames of sound and
   writes SNDTEST.TXT for the automated tests. */
static long snd_test_frames = -1;
static unsigned long snd_test_written, snd_test_pumps;
static int snd_test_peak;
static unsigned long snd_test_t0, snd_test_t1;

void SndMessage(int quiet, const char *text)
{
  static char buffer[48];
  if (!quiet) {
    printf("%s\n", text);
    return;
  }
  snprintf(buffer, sizeof(buffer), "%s", text);
  Msgptr = buffer;
  MessageOn = MsgCount;
}

/* --------------------------------------------------------------------- */
/* Conventional memory and the ISA DMA controller */

int SndDosAlloc(snddosmem *mem, unsigned bytes, unsigned boundary)
{
  int selector, segment;
  unsigned long start, end;
  /* Twice the size always contains a block that does not cross boundary. */
  segment = __dpmi_allocate_dos_memory((bytes * 2 + 15) >> 4, &selector);
  if (segment == -1) return 0;
  start = (unsigned long)segment << 4;
  end = start + bytes - 1;
  if ((start & ~(unsigned long)(boundary - 1)) != (end & ~(unsigned long)(boundary - 1)))
    start = (end & ~(unsigned long)(boundary - 1));
  mem->selector = selector;
  mem->linear = start;
  mem->phys = start;
  mem->bytes = bytes;
  {
    static const char zero[256];
    unsigned i;
    for (i = 0; i < bytes; i += sizeof(zero))
      dosmemput(zero, bytes - i < sizeof(zero) ? bytes - i : sizeof(zero), start + i);
  }
  return 1;
}

void SndDosFree(snddosmem *mem)
{
  if (mem->bytes) __dpmi_free_dos_memory(mem->selector);
  memset(mem, 0, sizeof(*mem));
}

static const unsigned char dma_page[8] = {0x87, 0x83, 0x81, 0x82, 0x8F, 0x8B, 0x89, 0x8A};

void SndIsaDmaStart(int ch, unsigned long phys, unsigned bytes, int autoinit)
{
  int c = ch & 3, wide = ch >= 4;
  unsigned mask = wide ? 0xD4 : 0x0A, mode = wide ? 0xD6 : 0x0B, flip = wide ? 0xD8 : 0x0C;
  unsigned addr = wide ? 0xC0 + c * 4 : c * 2, count = wide ? 0xC2 + c * 4 : c * 2 + 1;
  unsigned long a = wide ? (phys >> 1) & 0xFFFF : phys & 0xFFFF;
  unsigned n = (wide ? bytes / 2 : bytes) - 1;
  outportb(mask, 4 | c);
  outportb(flip, 0);
  /* Single transfer, memory to device, optional auto-initialize. */
  outportb(mode, (autoinit ? 0x58 : 0x48) | c);
  outportb(addr, a & 0xFF);
  outportb(addr, a >> 8);
  outportb(dma_page[ch], (phys >> 16) & (wide ? 0xFE : 0xFF));
  outportb(flip, 0);
  outportb(count, n & 0xFF);
  outportb(count, n >> 8);
  outportb(mask, c);
}

void SndIsaDmaStop(int ch)
{
  outportb(ch >= 4 ? 0xD4 : 0x0A, 4 | (ch & 3));
}

/* Bytes left in the current cycle, from the controller's count register. */
unsigned SndIsaDmaRemaining(int ch, unsigned bytes)
{
  int c = ch & 3, wide = ch >= 4, tries;
  unsigned flip = wide ? 0xD8 : 0x0C, count = wide ? 0xC2 + c * 4 : c * 2 + 1;
  unsigned a = 0, b = 0;
  for (tries = 0; tries < 8; tries++) {
    outportb(flip, 0);
    a = inportb(count);
    a |= inportb(count) << 8;
    outportb(flip, 0);
    b = inportb(count);
    b |= inportb(count) << 8;
    if (((a - b) & 0xFFFF) < 16) break;
  }
  b = (b + 1) & 0xFFFF;
  if (wide) b *= 2;
  return b > bytes ? 0 : b;
}

/* --------------------------------------------------------------------- */
/* PC speaker and LPT DAC through the PIT sample interrupt */

static __dpmi_paddr pit_oldvec;
static int pit_installed;
static unsigned pit_divisor;

static unsigned pit_open_rate(unsigned rate)
{
  unsigned d = (1193182 + rate / 2) / rate;
  if (d < 25) d = 25;
  if (d > 255) d = 255;
  pit_divisor = d;
  return 1193182 / d;
}

static unsigned pit_space(void)
{
  unsigned used = (SndPitWrite - SndPitRead) & (SND_PIT_RING - 1);
  /* Keep about 60 ms queued so slow frames do not drain the ring. */
  unsigned target = (1193182 / pit_divisor) / 16;
  if (target > SND_PIT_RING - 256) target = SND_PIT_RING - 256;
  return used >= target ? 0 : target - used;
}

static void pit_install(void)
{
  __dpmi_paddr handler;
  unsigned d = pit_divisor;
  SndPitDivisor = d;
  SndPitFrame = 0;
  SndPitBios = 0;
  SndPitRead = SndPitWrite = 0;
  __dpmi_get_protected_mode_interrupt_vector(8, &pit_oldvec);
  handler.selector = _my_cs();
  handler.offset32 = (unsigned long)SndPitHandler;
  disable();
  __dpmi_set_protected_mode_interrupt_vector(8, &handler);
  outportb(0x43, 0x36);
  outportb(0x40, d & 0xFF);
  outportb(0x40, d >> 8);
  enable();
  pit_installed = 1;
}

/* DeInitPostGame restores the game timer vector and rate. This only puts
   the previous vector back if the handler is still installed. */
static void pit_remove(void)
{
  __dpmi_paddr current;
  if (!pit_installed) return;
  pit_installed = 0;
  __dpmi_get_protected_mode_interrupt_vector(8, &current);
  if (current.offset32 == (unsigned long)SndPitHandler && current.selector == _my_cs()) {
    disable();
    __dpmi_set_protected_mode_interrupt_vector(8, &pit_oldvec);
    outportb(0x43, 0x36);
    outportb(0x40, 0);
    outportb(0x40, 0);
    enable();
  }
}

static void pit_queue(unsigned char value)
{
  SndPitRing[SndPitWrite] = value;
  SndPitWrite = (SndPitWrite + 1) & (SND_PIT_RING - 1);
}

static int speaker_open(int quiet) { (void)quiet; return 1; }
static void speaker_close(void) {}

/* The PIT sample rate is 1193182/divisor, within 0.2% of every ZSNES rate.
   The pulse rate is also the carrier, which is loud below about 16 kHz and
   disturbs the tone, so 8 and 11 kHz play at twice the rate through the
   resampler. The pulse width resolution is the divisor: 75 steps at 16 kHz,
   54 at 22 kHz, 25 at 48 kHz. */
static unsigned speaker_setrate(unsigned rate)
{
  return pit_open_rate(rate < 16000 ? rate * 2 : rate);
}

static void speaker_start(void)
{
  SndPitMode = 1;
  SndPitLast = pit_divisor / 2;
  /* Counter 2, low byte only, mode 0: each write starts one pulse. */
  outportb(0x43, 0x90);
  outportb(0x42, SndPitLast);
  outportb(0x61, inportb(0x61) | 3);
  pit_install();
}

static void speaker_stop(void)
{
  pit_remove();
  outportb(0x61, inportb(0x61) & 0xFC);
  SndPitMode = 0;
}

static void speaker_write(const short *pcm, unsigned frames)
{
  unsigned span = pit_divisor - 2, i;
  for (i = 0; i < frames; i++) {
    int s = (pcm[i * 2] + pcm[i * 2 + 1]) / 2 + 32768;
    pit_queue(1 + (unsigned)s * span / 65536);
  }
}

const sndbackend SndSpeaker = {
  "PC SPEAKER", speaker_open, speaker_close, speaker_setrate, speaker_start,
  speaker_stop, pit_space, speaker_write, NULL, NULL
};

static int lpt_open(int quiet)
{
  unsigned port = SndLptPort();
  SndPitPort = port;
  if (!quiet) printf("LPT DAC on port %Xh\n", port);
  return 1;
}

static void lpt_close(void) {}
static unsigned lpt_setrate(unsigned rate) { return pit_open_rate(rate); }

static void lpt_start(void)
{
  SndPitMode = 2;
  SndPitLast = 0x80;
  outportb(SndPitPort, 0x80);
  pit_install();
}

static void lpt_stop(void)
{
  pit_remove();
  outportb(SndPitPort, 0x80);
  SndPitMode = 0;
}

static void lpt_write(const short *pcm, unsigned frames)
{
  unsigned i;
  for (i = 0; i < frames; i++) {
    int s = (pcm[i * 2] + pcm[i * 2 + 1]) / 2;
    pit_queue((unsigned char)((s >> 8) + 128));
  }
}

const sndbackend SndLPT = {
  "LPT DAC", lpt_open, lpt_close, lpt_setrate, lpt_start, lpt_stop,
  pit_space, lpt_write, NULL, NULL
};

/* --------------------------------------------------------------------- */
/* Device selection and rendering */

static void snd_close(void)
{
  if (snd_running && snd_active) snd_active->stop();
  snd_running = 0;
  if (snd_ready && snd_active) snd_active->close();
  snd_ready = 0;
  snd_active = NULL;
  snd_rate_req = snd_rate = snd_render = 0;
}

/* Parses the Sound Blaster settings (SoundBlaster in zsnes.cfg, else
   BLASTER, else detection) with getblaster, which reads BLASTER. getblaster
   reports a missing variable in text mode only, so the GUI path checks for
   it first. */
static void snd_blaster(int quiet)
{
  static char parsed[32];
  const char *settings = SndBlasterSettings();
  if (snd_blaster_done && settings && !strcmp(parsed, settings)) return;
  if (!settings) {
    if (quiet) {
      SndMessage(1, "NO SOUND BLASTER FOUND");
      soundon = 0;
      return;
    }
    settings = "";
  } else {
    setenv("BLASTER", settings, 1);
  }
  snprintf(parsed, sizeof(parsed), "%s", settings);
  snd_blaster_done = 1;
  SBHDMA = 0;
  vibracard = 0;
  __asm__ __volatile__("pushal\n\tcall _getblaster\n\tpopal" ::: "memory", "cc");
  if (Force8b) SBHDMA = 0;
}

static void snd_select(int quiet)
{
  static unsigned serial;
  int device = SoundDevice < SND_DEVICES ? SoundDevice : SND_DEV_SB;
  int changed = serial != SndCfgSerial;
  serial = SndCfgSerial;
  if (device == SND_DEV_SB && device == snd_device) {
    snd_blaster(quiet);
    return;
  }
  if (device == snd_device && snd_ready && !changed) return;
  snd_close();
  snd_device = device;
  if (device == SND_DEV_SB) {
    snd_blaster(quiet);
    return;
  }
  snd_active = snd_backends[device];
  if (!snd_active->open(quiet)) {
    char text[48];
    sprintf(text, "%s NOT FOUND", snd_active->name);
    SndMessage(quiet, text);
    if (!quiet) {
      printf("Unable to enable sound.\n\nPress any key to continue.\n");
      __asm__ __volatile__("pushal\n\tcall _WaitForKey\n\tpopal" ::: "memory", "cc");
    }
    snd_active = NULL;
    soundon = 0;
    return;
  }
  snd_ready = 1;
  if (!quiet) {
    const char *card = snd_active->cardname ? snd_active->cardname() : NULL;
    printf("Sound output: %s%s%s\n", snd_active->name, card ? " - " : "", card ? card : "");
    /* DosExit leaves through int 21h without flushing stdio. */
    fflush(stdout);
  }
}

/* SystemInit: opens the configured device. Returns 1 for Sound Blaster so
   the caller applies the original BLASTER handling. */
int DOSSndSystemInit(void)
{
  const char *frames = getenv("ZSNES_SOUND_TEST_FRAMES");
  if (frames) snd_test_frames = atol(frames);
  snd_select(0);
  return snd_device == SND_DEV_SB;
}

/* AdjustFrequency: applies device and rate changes and returns the output
   rate, or 0 to use the Sound Blaster rate tables. */
unsigned DOSSndConfigure(void)
{
  unsigned rate;
  snd_select(1);
  if (snd_device == SND_DEV_SB) return 0;
  rate = snd_rates[SoundQuality < 7 ? SoundQuality : 2];
  if (snd_ready && rate != snd_rate_req) {
    unsigned diff;
    if (snd_running) snd_active->stop();
    snd_running = 0;
    snd_rate_req = rate;
    snd_rate = snd_active->setrate(rate);
    diff = snd_rate > rate ? snd_rate - rate : rate - snd_rate;
    snd_render = diff * 200 <= rate ? snd_rate : rate;
    snd_step = (unsigned long)(((unsigned long long)snd_render << 16) / snd_rate);
    snd_phase = 1UL << 16;
    memset(snd_in, 0, sizeof(snd_in));
  }
  BufferSizeB = StereoSound ? SND_BLOCK * 2 : SND_BLOCK;
  BufferSizeW = BufferSizeB * 2;
  return snd_render ? snd_render : rate;
}

void DOSSndStart(void)
{
  if (!snd_ready || snd_running || !soundon) return;
  if (!snd_rate) DOSSndConfigure();
  snd_active->start();
  snd_running = 1;
  if (!snd_test_t0) snd_test_t0 = _farpeekl(_dos_ds, 0x46C);
}

void DOSSndStop(void)
{
  if (snd_running && snd_active) snd_active->stop();
  snd_running = 0;
}

static void snd_render_block(void)
{
  unsigned i;
  if (csounddisable == 1 || (DSPMem[0x6C] & 0xC0)) {
    memset(DSPBuffer, 0, BufferSizeB * sizeof(int));
    memset(snd_pcm, 0, sizeof(snd_pcm));
    return;
  }
  __asm__ __volatile__("pushal\n\tcld\n\tcall _ProcessSoundBuffer\n\tpopal" ::: "memory", "cc");
  for (i = 0; i < SND_BLOCK; i++) {
    int l, r;
    if (StereoSound) {
      l = DSPBuffer[i * 2];
      r = DSPBuffer[i * 2 + 1];
    } else {
      l = r = DSPBuffer[i];
    }
    if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
    if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
    snd_pcm[i * 2] = l;
    snd_pcm[i * 2 + 1] = r;
    if (snd_test_frames >= 0) {
      if (abs(l) > snd_test_peak) snd_test_peak = abs(l);
      if (abs(r) > snd_test_peak) snd_test_peak = abs(r);
    }
  }
}

/* Fills snd_out with SND_BLOCK frames at the hardware rate. */
static const short *snd_produce(void)
{
  unsigned o;
  if (snd_render == snd_rate) {
    snd_render_block();
    return snd_pcm;
  }
  for (o = 0; o < SND_BLOCK; o++) {
    unsigned i = snd_phase >> 16, f = snd_phase & 0xFFFF;
    while (i >= SND_BLOCK) {
      snd_in[0] = snd_in[SND_BLOCK * 2];
      snd_in[1] = snd_in[SND_BLOCK * 2 + 1];
      snd_render_block();
      memcpy(snd_in + 2, snd_pcm, sizeof(snd_pcm));
      snd_phase -= (unsigned long)SND_BLOCK << 16;
      i = snd_phase >> 16;
    }
    snd_out[o * 2] = snd_in[i * 2] + (((snd_in[i * 2 + 2] - snd_in[i * 2]) * (int)f) >> 16);
    snd_out[o * 2 + 1] = snd_in[i * 2 + 1] + (((snd_in[i * 2 + 3] - snd_in[i * 2 + 1]) * (int)f) >> 16);
    snd_phase += snd_step;
  }
  return snd_out;
}

/* Counts frames for ZSNES_SOUND_TEST_FRAMES and exits through the
   quick-exit key, like a user pressing it. */
static void snd_test_frame(unsigned blocks)
{
  if (snd_test_frames < 0) return;
  snd_test_written += blocks * SND_BLOCK;
  if (++snd_test_pumps == (unsigned long)snd_test_frames) {
    snd_test_t1 = _farpeekl(_dos_ds, 0x46C);
    KeyQuickExit = 0x7E;
    pressed[0x7E] = 1;
  }
}

/* SoundProcess, once per emulated frame, for every device. */
void DOSSndPump(void)
{
  unsigned space, blocks = 0;
  if (!snd_running) {
    snd_test_frame(0);
    return;
  }
  space = snd_active->space();
  /* About 180 ms at 44.1 kHz, for refilling after a long stall. */
  while (space >= SND_BLOCK && blocks < 64) {
    snd_active->write(snd_produce(), SND_BLOCK);
    space -= SND_BLOCK;
    blocks++;
  }
  if (blocks && snd_active->flush) snd_active->flush();
  snd_test_frame(blocks);
}

/* DosExit: stops DMA and timer hooks before returning to DOS. */
void DOSSndShutdown(void)
{
  int device = snd_device;
  unsigned rate = snd_rate, render = snd_render;
  const char *name = snd_active ? snd_active->name : "SOUND BLASTER";
  const char *card = snd_active && snd_active->cardname ? snd_active->cardname() : "";
  snd_close();
  if (snd_test_frames >= 0) {
    FILE *f = fopen("SNDTEST.TXT", "w");
    if (f) {
      fprintf(f, "device=%d\nname=%s\ncard=%s\nrate=%u\nrender=%u\nframes=%lu\npumps=%lu\npeak=%d\nirq=%d\nirqs=%lu\nirqsmine=%lu\nticks=%lu\n",
              device, name, card ? card : "", rate, render, snd_test_written, snd_test_pumps,
              snd_test_peak, SndPciIrq, SndPciIrqs, SndPciIrqsMine, snd_test_t1 - snd_test_t0);
      fclose(f);
    }
  }
}
