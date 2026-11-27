# Shared DOS and Linux objects for make RELEASE=137.
.DEFAULT_GOAL := ALL
NDEFS = -DZSNES_136N -DZSNES_137N
ifeq ($(RELEASE),138)
NDEFS += -DZSNES_138N
endif
ZIPOBJ = zip/romfile.o zip/romarchive.o zip/rominflate.o zip/zpng.o
MAINOBJ += win/netreplay.o win/release137.o chips/sa1dma.o burn.o
BURN_SOURCE ?= ../../zsnes_1_51/src/effects/burn.c

burn.o: $(BURN_SOURCE)
	$(CC) $(CFLAGS) $(PORT_CFLAGS) -c -o $@ "$<"
