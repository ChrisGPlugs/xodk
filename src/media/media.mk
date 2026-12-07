# The media area: video playback, xodk::media.
# libxodk_media.a.
#
# The program stream's demultiplexer and the MPEG-1 and MPEG-2 video decoder are XODK's (program_stream.cpp,
# mpeg_video_decoder.cpp from pl_mpeg's MIT code, mpeg2_macroblocks.cpp from ISO/IEC 13818-2). The rest are other
# people's single-file libraries, kept inside libxodk: pl_mpeg (third_party/pl_mpeg, MIT) for MPEG-1 Layer II sound,
# compiled as the C it is, and dr_mp3 (SDL_mixer's copy, public domain or MIT-0) for the other MPEG audio layers, static
# inside audio_decoder.cpp. pl_mpeg's names (plm_) are made private (make/rules.mk) in its object and in the objects that
# call it, so a title may link its own pl_mpeg.

MEDIA_SOURCES := \
    src/media/video/program_stream.cpp \
    src/media/video/video_code_tables.cpp \
    src/media/video/inverse_transform.cpp \
    src/media/video/accurate_inverse_transform.cpp \
    src/media/video/picture_operations.cpp \
    src/media/video/picture_operations_simd.cpp \
    src/media/video/mpeg_video_decoder.cpp \
    src/media/video/mpeg2_macroblocks.cpp \
    src/media/video/audio_decoder.cpp \
    src/media/video/sound_output.cpp \
    src/media/video/sound_track.cpp \
    src/media/video/picture_renderer.cpp \
    src/media/video/player.cpp \
    src/media/video/frame_texture.cpp \
    src/media/c_api.cpp

PL_MPEG := third_party/pl_mpeg
DR_LIBS := third_party/SDL_mixer/src/dr_libs

MEDIA_ARCHIVE := $(LIBRARIES)/libxodk_media.a
MEDIA_OBJECTS := $(call xodk_objects,$(MEDIA_SOURCES))
# Rebuilt when this file's flags change. Private headers are named from src ("media/video/program_stream.h").
$(MEDIA_OBJECTS): $(XODK)/src/media/media.mk
$(MEDIA_OBJECTS): EXTRA_FLAGS := -I$(XODK)/src -isystem $(XODK)/$(PL_MPEG)
$(call xodk_objects,src/media/video/audio_decoder.cpp): EXTRA_FLAGS += -isystem $(XODK)/$(DR_LIBS)
# DrawFrameToTexture reaches the OpenGL engine's private framebuffer header, built with the engine's own flags.
$(call xodk_objects,src/media/video/frame_texture.cpp): EXTRA_FLAGS += -DCGLM_ALL_UNALIGNED -DGL_GLEXT_PROTOTYPES
$(MEDIA_OBJECTS): PRIVATE_SYMBOL_PREFIXES := plm_

# pl_mpeg's implementation: its header compiled as C, with its file reading on the C library's stdio (its header uses
# size_t and FILE without including their headers).
PL_MPEG_OBJECT := $(BUILD)/objects/$(PL_MPEG)/pl_mpeg.h.o
$(PL_MPEG_OBJECT): PRIVATE_SYMBOL_PREFIXES := plm_
$(PL_MPEG_OBJECT): $(XODK)/$(PL_MPEG)/pl_mpeg.h $(XODK)/make/toolchain.mk $(XODK)/src/media/media.mk | $(XODK_STAGED_HEADERS)
	@mkdir -p $(@D)
	@echo "[ CC   ] $(PL_MPEG)/pl_mpeg.h"
	$(QUIET)$(CC) $(XODK_CFLAGS) -x c -include stddef.h -include stdio.h -DPL_MPEG_IMPLEMENTATION -MD -MP -c -o $@ $<
	$(xodk_make_symbols_private)

$(MEDIA_ARCHIVE): $(MEDIA_OBJECTS) $(PL_MPEG_OBJECT)
XODK_ARCHIVES += $(MEDIA_ARCHIVE)

# The area's public headers (beside their code) and where they go in the SDK's include folder.
XODK_PUBLIC_HEADERS += \
    src/media/video/video.h:xodk/media/video.h \
    src/media/video/video.hpp:xodk/media/video.hpp
