# Run in a build directory containing a copy of the pinned zlib sources.
include zlib-sources.mk

CFLAGS ?= -O2
CPPFLAGS += -DHAVE_UNISTD_H -DHAVE_STDARG_H $(ZLIB_CPPFLAGS)

libz.a: $(ZLIB_SOURCES:.c=.o)
	$(AR) rcs $@ $^
