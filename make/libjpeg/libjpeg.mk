# libjpeg-turbo (third_party/libjpeg-turbo, unchanged) into libjpeg.a, with XODK's build configuration
# (make/libjpeg/jconfig.h, jconfigint.h). Its SIMD code needs nasm, so the C paths are used (jsimd_none.c).

LIBJPEG := third_party/libjpeg-turbo
LIBJPEG_SOURCES := $(addprefix $(LIBJPEG)/,jcapimin.c jcapistd.c jccoefct.c jccolor.c jcdctmgr.c jchuff.c jcicc.c jcinit.c \
    jcmainct.c jcmarker.c jcmaster.c jcomapi.c jcparam.c jcphuff.c jcprepct.c jcsample.c jctrans.c jdapimin.c jdapistd.c \
    jdatadst.c jdatasrc.c jdcoefct.c jdcolor.c jddctmgr.c jdhuff.c jdicc.c jdinput.c jdmainct.c jdmarker.c jdmaster.c \
    jdmerge.c jdphuff.c jdpostct.c jdsample.c jdtrans.c jerror.c jfdctflt.c jfdctfst.c jfdctint.c jidctflt.c jidctfst.c \
    jidctint.c jidctred.c jquant1.c jquant2.c jutils.c jmemmgr.c jmemnobs.c jaricom.c jcarith.c jdarith.c jsimd_none.c)

LIBJPEG_ARCHIVE := $(LIBRARIES)/libjpeg.a
LIBJPEG_OBJECTS := $(call xodk_objects,$(LIBJPEG_SOURCES))
# Rebuilt when this file's flags change.
$(LIBJPEG_OBJECTS): $(XODK)/make/libjpeg/libjpeg.mk
# Its private configuration (jconfigint.h) and its own headers; the public ones also ship in the SDK's include folder.
$(LIBJPEG_OBJECTS): EXTRA_FLAGS := -I$(XODK)/make/libjpeg -I$(XODK)/third_party/libjpeg-turbo
$(LIBJPEG_ARCHIVE): $(LIBJPEG_OBJECTS)
XODK_ARCHIVES += $(LIBJPEG_ARCHIVE)
