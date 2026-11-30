# picolibc, XODK's C library, built with plain make from the unchanged
# submodule: libc.a holds libc and libm. The source list is make/picolibc/sources.mk (tools/picolibc_sources.py); the
# configuration is make/picolibc/picolibc.h. XODK's own C runtime (src/runtime/c) supplies what picolibc leaves to
# the platform: start-up, files, locks, the heap and the memory functions.

include $(XODK)/make/picolibc/sources.mk

PICOLIBC := third_party/picolibc
PICOLIBC_ARCHIVE := $(LIBRARIES)/libc.a

# picolibc's own flags (its meson.build: c_args and common_options), and its include folders.
PICOLIBC_FLAGS := -D_LIBC -U_FORTIFY_SOURCE -ffreestanding -fno-builtin -fno-common -frounding-math -fsignaling-nans \
    -fno-builtin-copysignl -fno-stack-protector -ffunction-sections -Wno-unsupported-floating-point-opt \
    -Wno-ignored-optimization-argument -Wno-varargs \
    -include $(XODK)/make/picolibc/picolibc.h \
    -I$(XODK)/$(PICOLIBC)/libc/machine/x86 -I$(XODK)/$(PICOLIBC)/libc/stdio -I$(XODK)/$(PICOLIBC)/libc/locale \
    -I$(XODK)/$(PICOLIBC) -I$(XODK)/$(PICOLIBC)/libm/common

PICOLIBC_OBJECTS := $(call xodk_objects,$(addprefix $(PICOLIBC)/,$(PICOLIBC_SOURCES) $(PICOLIBC_FAST_SOURCES)))
# Rebuilt when this file's flags change.
$(PICOLIBC_OBJECTS): $(XODK)/make/picolibc/picolibc.mk
$(PICOLIBC_OBJECTS): EXTRA_FLAGS := $(PICOLIBC_FLAGS)
$(call xodk_objects,$(addprefix $(PICOLIBC)/,$(PICOLIBC_FAST_SOURCES))): XODK_OPTIMIZE := -O3

$(PICOLIBC_ARCHIVE): $(PICOLIBC_OBJECTS)
XODK_ARCHIVES += $(PICOLIBC_ARCHIVE)
