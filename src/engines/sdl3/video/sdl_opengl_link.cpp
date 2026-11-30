// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Brings SDL's OpenGL support (sdl_opengl.cpp) into a title: xodk.mk links this object, shipped as lib/sdl_opengl.o,
// into a title that uses OpenGL with SDL (XODK_SDL_OPENGL). The pointer below is read by nothing, so the linker drops it
// again; it only makes the linker take sdl_opengl.cpp from libxodk.a, whose installer sdl_video.cpp then finds through
// its weak reference. SDL's video kept in the title keeps the OpenGL support with it; without SDL's video it goes too.

extern "C" void xodk_sdl_install_opengl();

extern "C" void (*const xodk_sdl_opengl_link)() = xodk_sdl_install_opengl;
