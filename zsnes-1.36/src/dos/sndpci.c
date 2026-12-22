/* PCI sound cards for the DOS port, through the MPXPLAY drivers in the
   SBEMU tree (third_party/sbemu). The card plays from its own DMA buffer.
   dos/sndcard.c fills that buffer from the main loop. A card interrupt
   handler runs the driver's IRQ routine, which some drivers (ICH AC97) need
   to keep their buffer descriptors moving. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
#include <pc.h>
#include <dos.h>
#include <dpmi.h>
#include <go32.h>
#include <sys/nearptr.h>
#include "au_cards/au_cards.h"
#include "au_cards/pcibios.h"
#include "sndcard.h"

extern unsigned char SoundCardIndex;

static struct mpxplay_audioout_info_s pci_aui, pci_fm, pci_mpu;
static int pci_irq = -1, pci_isr_installed;
static __dpmi_paddr pci_oldisr;
static _go32_dpmi_seginfo pci_isrinfo;
/* Interrupt counts for SNDTEST.TXT. */
int SndPciIrq = -1;
unsigned long SndPciIrqs, SndPciIrqsMine;

/* --------------------------------------------------------------------- */
/* Support that SBEMU normally provides */

void DBG_Logi(const char *fmt, ...) { (void)fmt; }

/* The drivers' cprintf and textcolor (renamed by third_party/sbemu.mk). */
int sndcard_cprintf(const char *fmt, ...)
{
  va_list args;
  int n;
  va_start(args, fmt);
  n = vprintf(fmt, args);
  va_end(args);
  return n;
}

void sndcard_textcolor(int color) { (void)color; }
bool ser_puts(const char *s) { (void)s; return false; }

uint16_t PIC_GetIRQMask(void) { return inportb(0x21) | (inportb(0xA1) << 8); }

void PIC_SetIRQMask(uint16_t mask)
{
  outportb(0x21, mask & 0xFF);
  outportb(0xA1, mask >> 8);
}

void PIC_MaskIRQ(uint8_t irq)
{
  if (irq < 8) outportb(0x21, inportb(0x21) | (1 << irq));
  else if (irq < 16) outportb(0xA1, inportb(0xA1) | (1 << (irq - 8)));
}

void PIC_UnmaskIRQ(uint8_t irq)
{
  if (irq < 8) outportb(0x21, inportb(0x21) & ~(1 << irq));
  else if (irq < 16) {
    outportb(0xA1, inportb(0xA1) & ~(1 << (irq - 8)));
    outportb(0x21, inportb(0x21) & ~4);
  }
}

/* SBEMU maps XMS for bus-master buffers. Without an XMS driver, fall back
   to conventional memory, whose linear and physical addresses match when
   no V86 memory manager remaps it. */
extern int sbemu_unused_xms_allocmem(xmsmem_t *mem, unsigned int size);
extern void sbemu_unused_xms_freemem(xmsmem_t *mem);
#define PCI_DOSMEM_TAG 0xD05

int pds_dpmi_xms_allocmem(xmsmem_t *mem, unsigned int size)
{
  int selector, segment;
  unsigned long addr;
  if (sbemu_unused_xms_allocmem(mem, size)) return 1;
  if (!__djgpp_nearptr_enable()) return 0;
  segment = __dpmi_allocate_dos_memory((size + 4096 + 15) >> 4, &selector);
  if (segment == -1) return 0;
  addr = ((unsigned long)segment * 16 + 4095) & ~4095UL;
  mem->remap = PCI_DOSMEM_TAG;
  mem->xms = 0;
  mem->handle = selector;
  mem->physicalptr = (char *)addr;
  mem->linearptr = (char *)(addr + __djgpp_conventional_base);
  return 1;
}

void pds_dpmi_xms_freemem(xmsmem_t *mem)
{
  if (mem->remap == PCI_DOSMEM_TAG) {
    __dpmi_free_dos_memory(mem->handle);
    memset(mem, 0, sizeof(*mem));
  } else {
    sbemu_unused_xms_freemem(mem);
  }
}

/* --------------------------------------------------------------------- */
/* Card interrupt */

static void pci_isr(void)
{
  struct one_sndcard_info *card = pci_aui.card_handler;
  SndPciIrqs++;
  if (card && card->irq_routine && card->irq_routine(&pci_aui)) {
    SndPciIrqsMine++;
    if (pci_irq >= 8) outportb(0xA0, 0x20);
    outportb(0x20, 0x20);
    return;
  }
  /* A shared line raised by another device. */
  __asm__ __volatile__("pushfl\n\tlcall *%0" :: "m"(pci_oldisr) : "memory");
}

static void pci_isr_install(void)
{
  int vec;
  if (pci_irq < 0 || pci_irq > 15) return;
  vec = pci_irq < 8 ? 0x08 + pci_irq : 0x70 + pci_irq - 8;
  __dpmi_get_protected_mode_interrupt_vector(vec, &pci_oldisr);
  pci_isrinfo.pm_offset = (unsigned long)pci_isr;
  pci_isrinfo.pm_selector = _my_cs();
  if (_go32_dpmi_allocate_iret_wrapper(&pci_isrinfo)) return;
  {
    __dpmi_paddr handler;
    handler.offset32 = pci_isrinfo.pm_offset;
    handler.selector = pci_isrinfo.pm_selector;
    __dpmi_set_protected_mode_interrupt_vector(vec, &handler);
  }
  pci_isr_installed = 1;
  SndPciIrq = pci_irq;
  PIC_UnmaskIRQ(pci_irq);
}

static void pci_isr_remove(void)
{
  int vec;
  if (!pci_isr_installed) return;
  vec = pci_irq < 8 ? 0x08 + pci_irq : 0x70 + pci_irq - 8;
  __dpmi_set_protected_mode_interrupt_vector(vec, &pci_oldisr);
  _go32_dpmi_free_iret_wrapper(&pci_isrinfo);
  pci_isr_installed = 0;
}

/* --------------------------------------------------------------------- */
/* Backend */

static int pci_open(int quiet)
{
  memset(&pci_aui, 0, sizeof(pci_aui));
  /* Twice the SBEMU buffer (about 46 ms at 44.1 kHz) covers a 60 Hz refill. */
  pci_aui.card_controlbits = AUINFOS_CARDCNTRLBIT_DOUBLEDMA | (quiet ? AUINFOS_CARDCNTRLBIT_SILENT : 0);
  pci_aui.card_select_index = SoundCardIndex;
  AU_init(&pci_aui, &pci_fm, &pci_mpu);
  if (!pci_aui.card_handler) return 0;
  pci_irq = pci_aui.card_irq;
  if (pci_irq > 15) {
    pci_irq = pcibios_AssignIRQ(pci_aui.card_pci_dev);
    if (pci_irq != 0xFF) pci_aui.card_irq = pci_irq;
    else pci_irq = -1;
  }
  if (pci_irq >= 0) {
    PIC_MaskIRQ(pci_irq);
    pcibios_enable_interrupt(pci_aui.card_pci_dev);
  }
  AU_ini_interrupts(&pci_aui);
  if (!quiet) printf("PCI sound card: %s, IRQ %d\n", pci_aui.card_handler->shortname, pci_irq);
  return 1;
}

static void pci_close(void)
{
  pci_isr_remove();
  AU_close(&pci_aui, &pci_fm, &pci_mpu);
  pci_aui.card_handler = NULL;
}

static unsigned pci_setrate(unsigned rate)
{
  mpxplay_audio_decoder_info_s adi;
  memset(&adi, 0, sizeof(adi));
  adi.wave_id = MPXPLAY_WAVEID_PCM_SLE;
  adi.freq = rate;
  adi.filechannels = adi.outchannels = 2;
  adi.bits = 16;
  adi.bytespersample = 2;
  /* Ask the card for exactly this rate. Drivers pick the nearest rate the
     codec supports, and sndcard.c resamples if it is off by more than 0.5%. */
  pci_aui.freq_set = rate;
  AU_setrate(&pci_aui, &adi);
  AU_setmixer_init(&pci_aui);
  AU_setmixer_outs(&pci_aui, MIXER_SETMODE_ABSOLUTE, 100);
  AU_setmixer_one(&pci_aui, AU_MIXCHAN_MASTER, MIXER_SETMODE_ABSOLUTE, 90);
  return pci_aui.freq_card;
}

static void pci_start(void)
{
  if (!pci_isr_installed) pci_isr_install();
  AU_prestart(&pci_aui);
  AU_start(&pci_aui);
}

static void pci_stop(void)
{
  AU_stop(&pci_aui);
}

static unsigned pci_space(void)
{
  unsigned bytes;
  /* Also serve the driver without a usable interrupt line. */
  if (!pci_isr_installed && pci_aui.card_handler->irq_routine) {
    disable();
    pci_aui.card_handler->irq_routine(&pci_aui);
    enable();
  }
  pci_aui.card_outbytes = pci_aui.card_dmasize;
  bytes = AU_cardbuf_space(&pci_aui);
  return pci_aui.card_bytespersign ? bytes / pci_aui.card_bytespersign : 0;
}

static void pci_write(const short *pcm, unsigned frames)
{
  pci_aui.samplenum = frames * 2;
  pci_aui.pcm_sample = (short *)pcm;
  AU_writedata(&pci_aui);
}

static const char *pci_cardname(void)
{
  return pci_aui.card_handler ? pci_aui.card_handler->shortname : NULL;
}

/* DETECT in the PCI configuration dialog. Reports the open card, or opens
   and closes the configured one. */
const char *SndPciProbe(void)
{
  static char name[40];
  if (pci_aui.card_handler) return pci_aui.card_handler->shortname;
  if (!pci_open(1)) return NULL;
  snprintf(name, sizeof(name), "%s IRQ %d", pci_aui.card_handler->shortname, pci_irq);
  pci_close();
  return name;
}

const sndbackend SndPCI = {
  "PCI SOUND CARD", pci_open, pci_close, pci_setrate, pci_start, pci_stop,
  pci_space, pci_write, NULL, pci_cardname
};
