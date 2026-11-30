# zlib (third_party/zlib, unchanged), with its file functions (gzopen, ...), into libz.a.

ZLIB := third_party/zlib
ZLIB_SOURCES := $(addprefix $(ZLIB)/,adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
    infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)

ZLIB_ARCHIVE := $(LIBRARIES)/libz.a
ZLIB_OBJECTS := $(call xodk_objects,$(ZLIB_SOURCES))
# Rebuilt when this file's flags change.
$(ZLIB_OBJECTS): $(XODK)/make/zlib/zlib.mk
$(ZLIB_OBJECTS): EXTRA_FLAGS := -DHAVE_UNISTD_H -Wno-deprecated-non-prototype
$(ZLIB_ARCHIVE): $(ZLIB_OBJECTS)
XODK_ARCHIVES += $(ZLIB_ARCHIVE)
