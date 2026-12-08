XODK_TITLE := GL Compressed Textures
XODK_TITLE_ID := XO-092
XODK_SOURCES := main.cpp
# The pictures, compressed into DDS files with their mipmaps at build time (build/xbox/textures/*.dds).
XODK_TEXTURES := textures/stone_floor.png textures/leaves.png textures/stained_glass.png
# The font is built into the XBE with #embed (C23, which clang takes in C++ as an extension).
XODK_CXXFLAGS_EXTRA := -Wno-c23-extensions
include ../../../xodk.mk
