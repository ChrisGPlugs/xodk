# SDL3, built with plain make: SDL's unchanged source (third_party/SDL) and
# XODK's backends for it, all in this folder (one subfolder per SDL subsystem), into libSDL3.a. The backends use XODK's
# areas as any engine does. SDL's build configuration for the console is SDL_build_config.h here.
# (SDL_build_config.h keeps its name: SDL_internal.h includes it by that name. XODK's own files are sdl_*.cpp.)

SDL := third_party/SDL

# SDL's own code: the parts the console uses, and the generic or dummy drivers where XODK has no backend. XODK's audio
# and video backends take the names of SDL's dummy drivers (audio/sdl_audio.cpp, video/sdl_video.cpp), so SDL's
# own dummy audio and video drivers are not built.
SDL_SOURCES := \
    $(wildcard $(SDL)/src/*.c) \
    $(wildcard $(SDL)/src/atomic/*.c) \
    $(wildcard $(SDL)/src/audio/*.c) \
    $(wildcard $(SDL)/src/camera/*.c) \
    $(wildcard $(SDL)/src/core/*.c) \
    $(wildcard $(SDL)/src/cpuinfo/*.c) \
    $(wildcard $(SDL)/src/dialog/*.c) \
    $(wildcard $(SDL)/src/dynapi/*.c) \
    $(wildcard $(SDL)/src/events/*.c) \
    $(wildcard $(SDL)/src/filesystem/*.c) \
    $(wildcard $(SDL)/src/gpu/*.c) \
    $(wildcard $(SDL)/src/haptic/*.c) \
    $(wildcard $(SDL)/src/hidapi/*.c) \
    $(wildcard $(SDL)/src/io/*.c) \
    $(wildcard $(SDL)/src/io/generic/*.c) \
    $(filter-out %/SDL_steam_virtual_gamepad.c,$(wildcard $(SDL)/src/joystick/*.c)) \
    $(wildcard $(SDL)/src/joystick/virtual/*.c) \
    $(wildcard $(SDL)/src/libm/*.c) \
    $(wildcard $(SDL)/src/loadso/*.c) \
    $(wildcard $(SDL)/src/locale/*.c) \
    $(wildcard $(SDL)/src/main/*.c) \
    $(wildcard $(SDL)/src/misc/*.c) \
    $(wildcard $(SDL)/src/power/*.c) \
    $(wildcard $(SDL)/src/process/*.c) \
    $(wildcard $(SDL)/src/render/*.c) \
    $(wildcard $(SDL)/src/sensor/*.c) \
    $(wildcard $(SDL)/src/stdlib/*.c) \
    $(wildcard $(SDL)/src/storage/*.c) \
    $(wildcard $(SDL)/src/thread/*.c) \
    $(wildcard $(SDL)/src/time/*.c) \
    $(wildcard $(SDL)/src/timer/*.c) \
    $(wildcard $(SDL)/src/tray/*.c) \
    $(wildcard $(SDL)/src/video/*.c) \
    $(wildcard $(SDL)/src/video/yuv2rgb/*.c) \
    $(wildcard $(SDL)/src/camera/dummy/*.c) \
    $(wildcard $(SDL)/src/dialog/dummy/*.c) \
    $(wildcard $(SDL)/src/loadso/dummy/*.c) \
    $(wildcard $(SDL)/src/main/generic/*.c) \
    $(wildcard $(SDL)/src/misc/dummy/*.c) \
    $(wildcard $(SDL)/src/process/dummy/*.c) \
    $(wildcard $(SDL)/src/render/software/*.c) \
    $(wildcard $(SDL)/src/render/opengl/*.c) \
    $(wildcard $(SDL)/src/sensor/dummy/*.c) \
    $(filter-out %/SDL_genericstorage.c,$(wildcard $(SDL)/src/storage/generic/*.c)) \
    $(wildcard $(SDL)/src/tray/dummy/*.c) \
    $(filter-out %/SDL_systhread.c,$(wildcard $(SDL)/src/thread/windows/*.c)) \
    $(SDL)/src/thread/generic/SDL_syscond.c \
    $(SDL)/src/thread/generic/SDL_sysrwlock.c

# XODK's backends (C++).
# filesystem/sdl_generic_storage.cpp builds SDL's SDL_genericstorage.c (left out above) with the paths of Windows.
SDL3_BACKENDS := src/engines/sdl3
# (SDL libraries workstream) net/ is SDL_net's support, built into libSDL3_net.a by sdl3_net.mk; mixer/ is SDL_mixer's
# MIDI decoder, built into libSDL3_mixer.a by sdl3_mixer.mk.
SDL_SOURCES += $(wildcard $(SDL3_BACKENDS)/*.cpp) \
    $(filter-out $(SDL3_BACKENDS)/net/% $(SDL3_BACKENDS)/mixer/% $(SDL3_BACKENDS)/video/sdl_opengl_link.cpp,$(wildcard $(SDL3_BACKENDS)/*/*.cpp))

SDL_ARCHIVE := $(LIBRARIES)/libSDL3.a
SDL_OBJECTS := $(call xodk_objects,$(SDL_SOURCES))
# The library sees the platform header titles see (src/engines/sdl3/include/SDL3/SDL_platform_defines.h), ahead of SDL's.
SDL_FLAGS := -I$(XODK)/$(SDL3_BACKENDS) -I$(XODK)/$(SDL3_BACKENDS)/include -I$(XODK)/$(SDL)/include -I$(XODK)/$(SDL)/src \
    -DSDL_DISABLE_ALLOCA -DSDL_DISABLE_ANALYZE_MACROS -Wno-microsoft-include
# Rebuilt when this file's flags change.
$(SDL_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3.mk
$(SDL_OBJECTS): EXTRA_FLAGS := $(SDL_FLAGS)
# Platform (workstream: platform, system and conformance). wchar_t is 2 bytes here, as on Windows, but SDL's iconv takes
# a 4-byte wchar_t on every platform but Windows and OS/2; naming OS/2 to that one file makes "WCHAR_T" UTF-16, the
# only effect the name has there.
$(call xodk_objects,$(SDL)/src/stdlib/SDL_iconv.c): EXTRA_FLAGS += -DSDL_PLATFORM_OS2
# The backends written in C++ need libc++'s headers.
$(filter %.cpp.o,$(SDL_OBJECTS)): | $(LIBCXX_HEADERS)
$(SDL_ARCHIVE): $(SDL_OBJECTS)
XODK_ARCHIVES += $(SDL_ARCHIVE)

# The object that brings SDL's OpenGL support into a title (video/sdl_opengl_link.cpp), shipped beside the archives as
# lib/sdl_opengl.o for xodk.mk.
SDL_OPENGL_LINK_OBJECT := $(call xodk_objects,$(SDL3_BACKENDS)/video/sdl_opengl_link.cpp)
$(XODK_SDK)/lib/sdl_opengl.o: $(SDL_OPENGL_LINK_OBJECT)
	@mkdir -p $(@D)
	$(QUIET)cp $< $@
XODK_SDK_FILES += $(XODK_SDK)/lib/sdl_opengl.o
