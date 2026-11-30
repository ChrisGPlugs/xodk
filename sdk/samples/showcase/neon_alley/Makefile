XODK_TITLE := Neon Alley
XODK_TITLE_ID := XO-060
XODK_SOURCES := main.cpp scene.cpp procedural_textures.cpp texture_cache.cpp shaders.cpp renderer.cpp light_shafts.cpp atmosphere.cpp \
    finale_sign.cpp sound.cpp signs.cpp hud.cpp options.cpp passes.cpp loading.cpp splash.cpp
# The font is built into the XBE with #embed (C23, which clang takes in C++ as an extension); the music goes on the disc.
XODK_CXXFLAGS_EXTRA := -Wno-c23-extensions
# Exceptions, so a failed allocation (std::bad_alloc) falls back to a smaller video mode or shows an error on screen.
XODK_EXCEPTIONS := yes
# make NEON_ALLEY_BENCHMARK=yes: the GPU benchmark runs by itself three seconds after the splash (its lines go to the
# log), for a console nobody holds the pad of.
ifeq ($(NEON_ALLEY_BENCHMARK),yes)
XODK_CXXFLAGS_EXTRA += -DNEON_ALLEY_BENCHMARK_AT_START
endif
XODK_DISC_FILES := music
include ../../../xodk.mk
