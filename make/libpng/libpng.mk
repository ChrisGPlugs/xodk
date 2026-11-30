# libpng (third_party/libpng, unchanged) into libpng.a, with XODK's build configuration (make/libpng/pnglibconf.h).

LIBPNG := third_party/libpng
LIBPNG_SOURCES := $(addprefix $(LIBPNG)/,png.c pngerror.c pngget.c pngmem.c pngpread.c pngread.c pngrio.c pngrtran.c \
    pngrutil.c pngset.c pngtrans.c pngwio.c pngwrite.c pngwtran.c pngwutil.c)

LIBPNG_ARCHIVE := $(LIBRARIES)/libpng.a
LIBPNG_OBJECTS := $(call xodk_objects,$(LIBPNG_SOURCES))
# Rebuilt when this file's flags change.
$(LIBPNG_OBJECTS): $(XODK)/make/libpng/libpng.mk
$(LIBPNG_OBJECTS): EXTRA_FLAGS := -I$(XODK)/make/libpng -I$(XODK)/third_party/libpng
$(LIBPNG_ARCHIVE): $(LIBPNG_OBJECTS)
XODK_ARCHIVES += $(LIBPNG_ARCHIVE)
