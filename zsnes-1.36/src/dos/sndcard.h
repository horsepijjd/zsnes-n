/* Sound output for the DOS port beyond the Sound Blaster DMA code in
   cpu/dspproc.asm. dos/sndcard.c renders DSP blocks in the main loop and
   writes them to one of these backends. */
#ifndef ZSNES_SNDCARD_H
#define ZSNES_SNDCARD_H

/* Values of SoundDevice in zsnes.cfg and the GUI. */
enum {
  SND_DEV_SB,      /* Sound Blaster family through BLASTER (original path) */
  SND_DEV_PCI,     /* MPXPLAY PCI drivers, first or SoundCardIndex-th card */
  SND_DEV_SPEAKER, /* PC speaker, pulse-width modulated through PIT 2 */
  SND_DEV_LPT,     /* LPT DAC (Covox, Disney Sound Source) */
  SND_DEV_GUS,     /* Gravis Ultrasound through ULTRASND */
  SND_DEV_WSS,     /* Windows Sound System (AD1848/CS4231) */
  SND_DEVICES
};

/* One output backend. Frames are interleaved stereo signed 16-bit. */
typedef struct sndbackend {
  const char *name;
  /* Detects the hardware. Prints details unless quiet is set. */
  int (*open)(int quiet);
  void (*close)(void);
  /* Sets the sample rate and returns the rate the hardware plays. */
  unsigned (*setrate)(unsigned rate);
  void (*start)(void);
  void (*stop)(void);
  /* Frames that can be written now without overwriting unplayed data. */
  unsigned (*space)(void);
  void (*write)(const short *pcm, unsigned frames);
  /* Optional: submits the frames written since the last flush. */
  void (*flush)(void);
  /* Optional: hardware name shown after detection. */
  const char *(*cardname)(void);
} sndbackend;

extern const sndbackend SndPCI, SndSpeaker, SndLPT, SndGUS, SndWSS;

/* Conventional memory block for ISA DMA. linear addresses DOS memory. */
typedef struct {
  int selector;
  unsigned long linear;
  unsigned long phys;
  unsigned bytes;
} snddosmem;

int SndDosAlloc(snddosmem *mem, unsigned bytes, unsigned boundary);
void SndDosFree(snddosmem *mem);

/* ISA DMA controller helpers for channels 0-3 and 5-7. */
void SndIsaDmaStart(int channel, unsigned long phys, unsigned bytes, int autoinit);
void SndIsaDmaStop(int channel);
unsigned SndIsaDmaRemaining(int channel, unsigned bytes);

/* Device settings from zsnes.cfg or the environment (dos/sndcfg.c). */
const char *SndBlasterSettings(void);
const char *SndGusSettings(void);
void SndWssSettings(unsigned *port, int *dma);
unsigned SndLptPort(void);

/* Shows an in-game message (or prints it when the GUI is not running). */
void SndMessage(int quiet, const char *text);

#endif
