# Shared DOS and Linux objects for make RELEASE=137.
.DEFAULT_GOAL := ALL
NDEFS = -DZSNES_136N -DZSNES_137N
ifneq ($(filter 138 139,$(RELEASE)),)
NDEFS += -DZSNES_138N
endif
ifeq ($(RELEASE),139)
NDEFS += -DZSNES_139N
endif
ZIPOBJ = zip/romfile.o zip/romarch.o zip/zpng.o
MAINOBJ += win/netrepl.o win/rel137.o nopts.o chips/sa1dma.o burn.o
BURN_SOURCE ?= ../../zsnes_1_51/src/effects/burn.c

burn.o: $(BURN_SOURCE)
	$(CC) $(CFLAGS) $(PORT_CFLAGS) -c -o $@ "$<"
