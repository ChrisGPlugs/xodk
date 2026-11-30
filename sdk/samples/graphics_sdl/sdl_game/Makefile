XODK_TITLE := SDL Game
XODK_TITLE_ID := XO-082
XODK_SOURCES := main.cpp
# The font is built into the XBE with #embed (C23, which clang takes in C++ as an extension); the music goes on the disc.
XODK_CXXFLAGS_EXTRA := -Wno-c23-extensions
XODK_DISC_FILES := music
include ../../../xodk.mk
