# Builds the MPXPLAY sound card drivers from the pinned SBEMU tree into
# libaucard.a for the ZSNES-N DOS port. Run in a scratch build directory:
#   make -f sbemu.mk SBEMU_DIR=/path/to/third_party/sbemu CC=... AR=...
# SBEMU adapts the MPXPLAY au_cards code for DJGPP. ZSNES-N links the card
# drivers and the PCI helpers, not the SBEMU emulation layer.

SBEMU_DIR ?= sbemu
CFLAGS ?= -Os -march=i486
SBEMU_CPPFLAGS = -I$(SBEMU_DIR)/mpxplay -I$(SBEMU_DIR)/sbemu -I$(SBEMU_DIR)/drivers/include \
	-D__DOS__ -DSBEMU -DDEBUG=0 -DNDEBUG -fcommon \
	-Dcprintf=sndcard_cprintf -Dtextcolor=sndcard_textcolor
# SBEMU's sources share tentative definitions across files, hence -fcommon.
# The detection messages go through dos/sndpci.c, since libc's conio module
# defines textcolor, which the emulator already uses as a symbol name.
# au_base.c allocates DMA buffers from XMS. ZSNES-N supplies its own
# conventional-memory allocator under the original names (dos/sndcard.c).
au_cards/au_base.o: SBEMU_CPPFLAGS += -Dpds_dpmi_xms_allocmem=sbemu_unused_xms_allocmem \
	-Dpds_dpmi_xms_freemem=sbemu_unused_xms_freemem

AUCARD_SOURCES = \
	mpxplay/au_cards/ac97_def.c mpxplay/au_cards/ak4531_def.c \
	mpxplay/au_cards/au_base.c mpxplay/au_cards/au_cards.c \
	mpxplay/au_cards/au_linux.c mpxplay/au_cards/dmairq.c \
	mpxplay/au_cards/ioport.c mpxplay/au_cards/pcibios.c \
	mpxplay/au_cards/sc_allegro.c mpxplay/au_cards/sc_als4000.c \
	mpxplay/au_cards/sc_cmi.c mpxplay/au_cards/sc_cs4281.c \
	mpxplay/au_cards/sc_cs5535.c mpxplay/au_cards/sc_ctxfi.c \
	mpxplay/au_cards/sc_e1370.c mpxplay/au_cards/sc_e1371.c \
	mpxplay/au_cards/sc_emu10k1x.c mpxplay/au_cards/sc_ich.c \
	mpxplay/au_cards/sc_inthd.c mpxplay/au_cards/sc_null.c \
	mpxplay/au_cards/sc_oxygen.c mpxplay/au_cards/sc_sbl24.c \
	mpxplay/au_cards/sc_sbliv.c mpxplay/au_cards/sc_trident.c \
	mpxplay/au_cards/sc_via82.c mpxplay/au_cards/sc_ymf.c \
	drivers/ctxfi/ctsrc.c drivers/ctxfi/ctresource.c drivers/ctxfi/ctmixer.c \
	drivers/ctxfi/ctimap.c drivers/ctxfi/ctamixer.c drivers/ctxfi/ctatc.c \
	drivers/ctxfi/cttimer.c drivers/ctxfi/ctdaio.c drivers/ctxfi/ctpcm.c \
	drivers/ctxfi/cthardware.c drivers/ctxfi/ctvmem.c \
	drivers/ctxfi/cthw20k1.c drivers/ctxfi/cthw20k2.c \
	drivers/emu10k1/emu10k1x.c \
	drivers/trident/trident_main.c drivers/trident/trident_memory.c \
	drivers/als4000/als4000.c drivers/als4000/sb_common.c drivers/als4000/sb_mixer.c \
	drivers/oxygen/xonar_dg.c drivers/oxygen/xonar_dg_mixer.c drivers/oxygen/xonar_lib.c \
	drivers/oxygen/oxygen.c drivers/oxygen/oxygen_io.c drivers/oxygen/oxygen_lib.c \
	drivers/oxygen/oxygen_pcm.c drivers/oxygen/oxygen_mixer.c \
	drivers/maestro3/maestro3.c

# Object names keep the last directory so equal file names cannot collide.
# The caller creates AUCARD_DIRS before running make.
AUCARD_DIRS = au_cards ctxfi emu10k1 trident als4000 oxygen maestro3
AUCARD_OBJECTS = $(foreach s,$(AUCARD_SOURCES),$(lastword $(subst /, ,$(dir $(s))))/$(notdir $(s:.c=.o)))

libaucard.a: $(AUCARD_OBJECTS)
	$(AR) rcs $@ $^

# SBEMU's ICH driver fills 8 of the 32 buffer descriptors and advances the
# last valid index modulo 8, but the controller's index runs modulo 32, so
# playback walks into the empty descriptors and stops. Its AC97 clock check
# also misjudges the rate with the 55 ms BIOS timer. The build script writes a
# copy with all 32 descriptors, as in Mpxplay, and without the clock check, as
# in VSBHDA 1.8, to fixed/sc_ich.c.
au_cards/sc_ich.o: fixed/sc_ich.c
	$(CC) $(CFLAGS) $(SBEMU_CPPFLAGS) -I$(SBEMU_DIR)/mpxplay/au_cards -c -o $@ $<

define aucard_rule
$(lastword $(subst /, ,$(dir $(1))))/$(notdir $(1:.c=.o)): $(SBEMU_DIR)/$(1)
	$$(CC) $$(CFLAGS) $$(SBEMU_CPPFLAGS) -c -o $$@ $$<
endef
$(foreach s,$(filter-out mpxplay/au_cards/sc_ich.c,$(AUCARD_SOURCES)),$(eval $(call aucard_rule,$(s))))
