/* Sound device settings and the CONFIG dialog in the Sound window.

   Each device's settings override its environment variable (BLASTER,
   ULTRASND) and are saved in zsnes.cfg. An empty setting means the
   environment or automatic detection. The dialog asks this module for
   rows of label and value text; clicking a value cycles it. DETECT probes
   the hardware and fills in what it finds. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pc.h>
#include <dos.h>
#include <go32.h>
#include <sys/farptr.h>
#include "sndcard.h"

extern unsigned char SoundCardIndex, cfgforce8b, Force8b;

/* Saved in zsnes.cfg (cfgload.asm). */
char SoundCfgSB[32], SoundCfgGUS[32], SoundCfgWSS[16], SoundCfgLPT[8];
/* Bumped when a setting changes, so sndcard.c reopens the device. */
unsigned SndCfgSerial;

extern int SndGusProbe(unsigned port);
extern int SndWssProbe(unsigned port);
extern int SndWssDetect(unsigned *port, int *dma);
extern const char *SndPciProbe(void);
extern unsigned char NOptNoSoundDetect;

static int cfg_dev;
static char cfg_status[48];
static char cfg_value[24];

/* --------------------------------------------------------------------- */
/* Settings used by the drivers */

static const char *sb_auto(void);

/* BLASTER as DOS passed it. sndcard.c later sets BLASTER to the chosen
   settings for getblaster, so read the original only once. */
static const char *env_blaster(void)
{
  static int read;
  static char *value;
  if (!read) {
    const char *s = getenv("BLASTER");
    read = 1;
    value = s ? strdup(s) : NULL;
  }
  return value;
}

/* zsnes.cfg settings, else BLASTER, else what detection found (detecting
   on first use). Returns NULL when no card answers. */
const char *SndBlasterSettings(void)
{
  if (SoundCfgSB[0]) return SoundCfgSB;
  if (env_blaster()) return env_blaster();
  return sb_auto();
}

const char *SndGusSettings(void)
{
  return SoundCfgGUS[0] ? SoundCfgGUS : getenv("ULTRASND");
}

void SndWssSettings(unsigned *port, int *dma)
{
  unsigned p = 0;
  int d = -1;
  if (SoundCfgWSS[0]) sscanf(SoundCfgWSS, "%x,%d", &p, &d);
  *port = p;
  *dma = d;
}

static unsigned bios_lpt(int n)
{
  return _farpeekw(_dos_ds, 0x408 + n * 2);
}

unsigned SndLptPort(void)
{
  unsigned port = 0;
  if (SoundCfgLPT[0] == 'L') port = bios_lpt(SoundCfgLPT[3] - '1');
  else if (SoundCfgLPT[0]) sscanf(SoundCfgLPT, "%x", &port);
  else port = bios_lpt(0);
  return port ? port : 0x378;
}

/* --------------------------------------------------------------------- */
/* Sound Blaster */

typedef struct { unsigned port, irq, dma, hdma, type; } sbcfg;

static const unsigned sb_ports[] = {0x220, 0x240, 0x260, 0x280};
static const unsigned sb_irqs[] = {2, 5, 7, 10};
static const unsigned sb_dmas[] = {0, 1, 3};
static const unsigned sb_hdmas[] = {0, 5, 6, 7};
static const unsigned sb_types[] = {1, 3, 2, 4, 6};
static const char *const sb_typenames[] = {"", "SB 1.X", "SB PRO", "SB 2.0", "SB PRO 2", "", "SB16"};

static void sb_parse(const char *s, sbcfg *c)
{
  c->port = 0x220; c->irq = 5; c->dma = 1; c->hdma = 0; c->type = 6;
  if (!s) return;
  while (*s) {
    char key = *s++;
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    if (key == 'A') c->port = strtoul(s, NULL, 16);
    else if (key == 'I') c->irq = atoi(s);
    else if (key == 'D') c->dma = atoi(s);
    else if (key == 'H') c->hdma = atoi(s);
    else if (key == 'T') c->type = atoi(s);
    while (*s && *s != ' ') s++;
    while (*s == ' ') s++;
  }
}

static void sb_format(const sbcfg *c, char *out, size_t size)
{
  if (c->hdma)
    snprintf(out, size, "A%X I%u D%u H%u T%u", c->port, c->irq, c->dma, c->hdma, c->type);
  else
    snprintf(out, size, "A%X I%u D%u T%u", c->port, c->irq, c->dma, c->type);
}

static void sb_store(const sbcfg *c)
{
  sb_format(c, SoundCfgSB, sizeof(SoundCfgSB));
  SndCfgSerial++;
}

static int sb_reset(unsigned port)
{
  int i, j;
  outportb(port + 6, 1);
  for (i = 0; i < 8; i++) inportb(port + 6);
  outportb(port + 6, 0);
  for (j = 0; j < 1000; j++) {
    if ((inportb(port + 0x0E) & 0x80) && inportb(port + 0x0A) == 0xAA) return 1;
    for (i = 0; i < 20; i++) inportb(0x80);
  }
  return 0;
}

static int sb_write(unsigned port, unsigned value)
{
  long n;
  for (n = 0; n < 100000 && (inportb(port + 0x0C) & 0x80); n++);
  outportb(port + 0x0C, value);
  return n < 100000;
}

static int sb_read(unsigned port)
{
  long n;
  for (n = 0; n < 100000 && !(inportb(port + 0x0E) & 0x80); n++);
  return n < 100000 ? inportb(port + 0x0A) : -1;
}

static unsigned pic_irr(void)
{
  outportb(0x20, 0x0A);
  outportb(0xA0, 0x0A);
  return inportb(0x20) | (inportb(0xA0) << 8);
}

/* Finds the DSP, then reads IRQ and DMA from the SB16 mixer or makes an
   older DSP raise its interrupt and transfer a few bytes. Values it cannot
   find keep those in c. Returns the DSP version, or 0 without a card. */
static unsigned sb_find(sbcfg *c)
{
  unsigned i, major = 0, minor = 0;
  for (i = 0; i < 4 && !sb_reset(sb_ports[i]); i++);
  if (i == 4) return 0;
  c->port = sb_ports[i];
  sb_write(c->port, 0xE1);
  major = sb_read(c->port);
  minor = sb_read(c->port);
  if (major == (unsigned)-1 || major == 0) major = 1, minor = 0;
  if (major >= 4) {
    unsigned irq, dma;
    outportb(c->port + 4, 0x80);
    irq = inportb(c->port + 5);
    outportb(c->port + 4, 0x81);
    dma = inportb(c->port + 5);
    c->irq = irq & 1 ? 2 : irq & 2 ? 5 : irq & 4 ? 7 : irq & 8 ? 10 : c->irq;
    c->dma = dma & 1 ? 0 : dma & 2 ? 1 : dma & 8 ? 3 : c->dma;
    c->hdma = dma & 0x20 ? 5 : dma & 0x40 ? 6 : dma & 0x80 ? 7 : 0;
    c->type = 6;
  } else {
    unsigned before, after, bit;
    long n;
    snddosmem mem;
    disable();
    before = pic_irr();
    sb_write(c->port, 0xF2);
    for (n = 0; n < 20000 && ((after = pic_irr()) & ~before & 0x04A4) == 0; n++);
    bit = after & ~before;
    inportb(c->port + 0x0E);
    enable();
    if (bit & 0x0004) c->irq = 2;
    else if (bit & 0x0020) c->irq = 5;
    else if (bit & 0x0080) c->irq = 7;
    else if (bit & 0x0400) c->irq = 10;
    if (SndDosAlloc(&mem, 64, 0x10000)) {
      for (i = 0; i < 3; i++) {
        SndIsaDmaStart(sb_dmas[i], mem.phys, 32, 0);
        sb_write(c->port, 0x40);
        sb_write(c->port, 0xA6);           /* about 11 kHz */
        sb_write(c->port, 0x14);
        sb_write(c->port, 31);
        sb_write(c->port, 0);
        for (n = 0; n < 200000 && SndIsaDmaRemaining(sb_dmas[i], 32); n++);
        SndIsaDmaStop(sb_dmas[i]);
        inportb(c->port + 0x0E);
        if (!SndIsaDmaRemaining(sb_dmas[i], 32)) {
          c->dma = sb_dmas[i];
          break;
        }
        sb_reset(c->port);
      }
      SndDosFree(&mem);
    }
    c->hdma = 0;
    c->type = major >= 3 ? 4 : major == 2 ? 3 : 1;
  }
  sb_reset(c->port);
  return major << 8 | (minor & 0xFF);
}

static void sb_detect(void)
{
  sbcfg c;
  unsigned version;
  sb_parse(SoundCfgSB[0] ? SoundCfgSB : env_blaster(), &c);
  version = sb_find(&c);
  if (!version) {
    strcpy(cfg_status, "NO SOUND BLASTER FOUND");
    return;
  }
  sb_store(&c);
  snprintf(cfg_status, sizeof(cfg_status), "DSP %u.%02u AT %X IRQ %u DMA %u",
           version >> 8, version & 0xFF, c.port, c.irq, c.dma);
}

/* Detection result in BLASTER format, found once per run. */
static const char *sb_auto(void)
{
  static int done;
  static char found[32];
  /* ZSNES-N options: Don't Autodetect Sound (the DETECT button still probes). */
  if (NOptNoSoundDetect) return NULL;
  if (!done) {
    sbcfg c;
    done = 1;
    sb_parse(NULL, &c);
    if (sb_find(&c)) sb_format(&c, found, sizeof(found));
  }
  return found[0] ? found : NULL;
}

/* --------------------------------------------------------------------- */
/* Gravis Ultrasound */

typedef struct { unsigned port, dma, dma2, irq, irq2; } guscfg;
static const unsigned gus_ports[] = {0x210, 0x220, 0x230, 0x240, 0x250, 0x260};
static const unsigned gus_dmas[] = {1, 3, 5, 6, 7};
static const unsigned gus_irqs[] = {2, 3, 5, 7, 11, 12, 15};

static void gus_parse(guscfg *c)
{
  const char *s = SndGusSettings();
  c->port = 0x240; c->dma = 3; c->dma2 = 3; c->irq = 5; c->irq2 = 5;
  if (s) sscanf(s, "%x,%u,%u,%u,%u", &c->port, &c->dma, &c->dma2, &c->irq, &c->irq2);
}

static void gus_store(const guscfg *c)
{
  snprintf(SoundCfgGUS, sizeof(SoundCfgGUS), "%X,%u,%u,%u,%u", c->port, c->dma, c->dma2, c->irq, c->irq2);
  SndCfgSerial++;
}

/* --------------------------------------------------------------------- */
/* Rows */

static const char *const dev_titles[SND_DEVICES] = {
  "SOUND BLASTER", "PCI SOUND CARD", "PC SPEAKER", "LPT DAC", "GRAVIS ULTRASOUND", "WIN SOUND SYSTEM"
};

static unsigned next_of(const unsigned *list, unsigned count, unsigned value)
{
  unsigned i;
  for (i = 0; i < count; i++)
    if (list[i] == value) return list[(i + 1) % count];
  return list[0];
}

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

void SndCfgOpen(int device)
{
  cfg_dev = device < SND_DEVICES ? device : 0;
  cfg_status[0] = 0;
}

const char *SndCfgTitle(void) { return dev_titles[cfg_dev]; }

int SndCfgRows(void)
{
  static const int rows[SND_DEVICES] = {6, 1, 0, 1, 5, 2};
  return rows[cfg_dev];
}

const char *SndCfgLabel(int row)
{
  static const char *const sb[] = {"PORT", "IRQ", "DMA", "HIGH DMA", "TYPE", "FORCE 8-BIT"};
  static const char *const gus[] = {"PORT", "DMA", "DMA 2", "IRQ", "IRQ 2"};
  static const char *const wss[] = {"PORT", "DMA"};
  switch (cfg_dev) {
  case SND_DEV_SB: return sb[row];
  case SND_DEV_PCI: return "CARD";
  case SND_DEV_LPT: return "PORT";
  case SND_DEV_GUS: return gus[row];
  case SND_DEV_WSS: return wss[row];
  }
  return "";
}

const char *SndCfgValue(int row)
{
  cfg_value[0] = 0;
  if (cfg_dev == SND_DEV_SB) {
    sbcfg c;
    sb_parse(SndBlasterSettings(), &c);
    switch (row) {
    case 0: sprintf(cfg_value, "%X", c.port); break;
    case 1: sprintf(cfg_value, "%u", c.irq); break;
    case 2: sprintf(cfg_value, "%u", c.dma); break;
    case 3: if (c.hdma) sprintf(cfg_value, "%u", c.hdma); else strcpy(cfg_value, "NONE"); break;
    case 4: strcpy(cfg_value, c.type < 7 && sb_typenames[c.type][0] ? sb_typenames[c.type] : "SB16"); break;
    case 5: strcpy(cfg_value, cfgforce8b ? "ON" : "OFF"); break;
    }
  } else if (cfg_dev == SND_DEV_PCI) {
    if (SoundCardIndex) sprintf(cfg_value, "NUMBER %u", SoundCardIndex + 1);
    else strcpy(cfg_value, "FIRST FOUND");
  } else if (cfg_dev == SND_DEV_LPT) {
    if (!SoundCfgLPT[0]) strcpy(cfg_value, "BIOS LPT1");
    else if (SoundCfgLPT[0] == 'L') sprintf(cfg_value, "BIOS %s", SoundCfgLPT);
    else sprintf(cfg_value, "%s", SoundCfgLPT);
  } else if (cfg_dev == SND_DEV_GUS) {
    guscfg c;
    unsigned v[5];
    gus_parse(&c);
    v[0] = c.port; v[1] = c.dma; v[2] = c.dma2; v[3] = c.irq; v[4] = c.irq2;
    sprintf(cfg_value, row ? "%u" : "%X", v[row]);
  } else if (cfg_dev == SND_DEV_WSS) {
    unsigned port;
    int dma;
    SndWssSettings(&port, &dma);
    if (row == 0) { if (port) sprintf(cfg_value, "%X", port); else strcpy(cfg_value, "AUTO"); }
    else { if (dma >= 0) sprintf(cfg_value, "%d", dma); else strcpy(cfg_value, "AUTO"); }
  }
  return cfg_value;
}

void SndCfgCycle(int row)
{
  cfg_status[0] = 0;
  if (cfg_dev == SND_DEV_SB) {
    sbcfg c;
    if (row == 5) {
      cfgforce8b ^= 1;
      Force8b = cfgforce8b;
      SndCfgSerial++;
      return;
    }
    sb_parse(SndBlasterSettings(), &c);
    if (row == 0) c.port = next_of(sb_ports, COUNT(sb_ports), c.port);
    if (row == 1) c.irq = next_of(sb_irqs, COUNT(sb_irqs), c.irq);
    if (row == 2) c.dma = next_of(sb_dmas, COUNT(sb_dmas), c.dma);
    if (row == 3) c.hdma = next_of(sb_hdmas, COUNT(sb_hdmas), c.hdma);
    if (row == 4) c.type = next_of(sb_types, COUNT(sb_types), c.type);
    sb_store(&c);
  } else if (cfg_dev == SND_DEV_PCI) {
    SoundCardIndex = (SoundCardIndex + 1) % 10;
    SndCfgSerial++;
  } else if (cfg_dev == SND_DEV_LPT) {
    static const char *const ports[] = {"", "LPT2", "LPT3", "378", "278", "3BC"};
    unsigned i;
    for (i = 0; i < COUNT(ports) && strcmp(ports[i], SoundCfgLPT); i++);
    strcpy(SoundCfgLPT, ports[(i + 1) % COUNT(ports)]);
    SndCfgSerial++;
  } else if (cfg_dev == SND_DEV_GUS) {
    guscfg c;
    gus_parse(&c);
    if (row == 0) c.port = next_of(gus_ports, COUNT(gus_ports), c.port);
    if (row == 1) c.dma = next_of(gus_dmas, COUNT(gus_dmas), c.dma);
    if (row == 2) c.dma2 = next_of(gus_dmas, COUNT(gus_dmas), c.dma2);
    if (row == 3) c.irq = next_of(gus_irqs, COUNT(gus_irqs), c.irq);
    if (row == 4) c.irq2 = next_of(gus_irqs, COUNT(gus_irqs), c.irq2);
    gus_store(&c);
  } else if (cfg_dev == SND_DEV_WSS) {
    static const unsigned ports[] = {0, 0x530, 0x604, 0xE80, 0xF40};
    static const int dmas[] = {-1, 0, 1, 3};
    unsigned port, i;
    int dma;
    SndWssSettings(&port, &dma);
    if (row == 0) port = next_of(ports, COUNT(ports), port);
    else {
      for (i = 0; i < COUNT(dmas) && dmas[i] != dma; i++);
      dma = dmas[(i + 1) % COUNT(dmas)];
    }
    if (!port && dma < 0) SoundCfgWSS[0] = 0;
    else snprintf(SoundCfgWSS, sizeof(SoundCfgWSS), "%X,%d", port, dma);
    SndCfgSerial++;
  }
}

void SndCfgDetect(void)
{
  cfg_status[0] = 0;
  switch (cfg_dev) {
  case SND_DEV_SB:
    sb_detect();
    break;
  case SND_DEV_PCI: {
    const char *name = SndPciProbe();
    snprintf(cfg_status, sizeof(cfg_status), "%s", name ? name : "NO PCI SOUND CARD FOUND");
    break;
  }
  case SND_DEV_SPEAKER:
    strcpy(cfg_status, "ALWAYS PRESENT");
    break;
  case SND_DEV_LPT:
    snprintf(cfg_status, sizeof(cfg_status), "LPT1 %X  LPT2 %X  LPT3 %X", bios_lpt(0), bios_lpt(1), bios_lpt(2));
    break;
  case SND_DEV_GUS: {
    guscfg c;
    unsigned i;
    gus_parse(&c);
    for (i = 0; i < COUNT(gus_ports) && !SndGusProbe(gus_ports[i]); i++);
    if (i == COUNT(gus_ports)) {
      strcpy(cfg_status, "NO ULTRASOUND FOUND");
      break;
    }
    c.port = gus_ports[i];
    gus_store(&c);
    snprintf(cfg_status, sizeof(cfg_status), "FOUND AT %X", c.port);
    break;
  }
  case SND_DEV_WSS: {
    unsigned port = 0;
    int dma = -1;
    if (!SndWssDetect(&port, &dma)) {
      strcpy(cfg_status, "NO WSS CODEC FOUND");
      break;
    }
    snprintf(SoundCfgWSS, sizeof(SoundCfgWSS), "%X,%d", port, dma);
    SndCfgSerial++;
    snprintf(cfg_status, sizeof(cfg_status), "CODEC AT %X DMA %d", port, dma);
    break;
  }
  }
}

/* The second button clears the override. */
const char *SndCfgResetLabel(void)
{
  static const char *const labels[SND_DEVICES] = {
    "USE BLASTER", "FIRST CARD", "", "BIOS LPT1", "USE ULTRASND", "AUTO"
  };
  return labels[cfg_dev];
}

void SndCfgReset(void)
{
  switch (cfg_dev) {
  case SND_DEV_SB: SoundCfgSB[0] = 0; break;
  case SND_DEV_PCI: SoundCardIndex = 0; break;
  case SND_DEV_LPT: SoundCfgLPT[0] = 0; break;
  case SND_DEV_GUS: SoundCfgGUS[0] = 0; break;
  case SND_DEV_WSS: SoundCfgWSS[0] = 0; break;
  }
  SndCfgSerial++;
  if (cfg_dev == SND_DEV_GUS && !getenv("ULTRASND")) strcpy(cfg_status, "SET ULTRASND NOT FOUND");
  else cfg_status[0] = 0;
}

static const char *cfg_status_text(void)
{
  if (cfg_status[0]) return cfg_status;
  switch (cfg_dev) {
  case SND_DEV_SB:
    if (SoundCfgSB[0]) return "SETTINGS OVERRIDE BLASTER";
    if (env_blaster()) return "FROM SET BLASTER";
    if (NOptNoSoundDetect) return "NO SET BLASTER, NOT DETECTED";
    return sb_auto() ? "NO SET BLASTER, DETECTED" : "NO SOUND BLASTER FOUND";
  case SND_DEV_GUS: return SoundCfgGUS[0] ? "SETTINGS OVERRIDE ULTRASND" : "FROM SET ULTRASND";
  case SND_DEV_SPEAKER: return "NO SETTINGS";
  }
  return "";
}

/* The status in two lines of up to SND_CFG_STATUS_WIDTH characters,
   upper case for the GUI font. */
#define SND_CFG_STATUS_WIDTH 28
const char *SndCfgStatus(int line)
{
  static char out[SND_CFG_STATUS_WIDTH + 1];
  const char *s = cfg_status_text();
  size_t len = strlen(s), cut = len, i;
  if (len > SND_CFG_STATUS_WIDTH) {
    for (cut = SND_CFG_STATUS_WIDTH; cut > 0 && s[cut] != ' '; cut--);
    if (!cut) cut = SND_CFG_STATUS_WIDTH;
  }
  if (line) {
    s += cut;
    while (*s == ' ') s++;
    cut = strlen(s);
  }
  if (cut > SND_CFG_STATUS_WIDTH) cut = SND_CFG_STATUS_WIDTH;
  for (i = 0; i < cut; i++) out[i] = toupper((unsigned char)s[i]);
  out[cut] = 0;
  return out;
}
