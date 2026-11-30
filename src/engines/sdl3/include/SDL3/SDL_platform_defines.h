// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's platform macros for the original Xbox (src/engines/sdl3/README.md, "The platform"). The SDK ships this file in
// place of SDL's own SDL_platform_defines.h, and the SDL library is built with it too, so titles and the library agree.
//
// Titles are compiled for i686-pc-windows-gnu, so the compiler defines _WIN32; SDL's own header would then select
// SDL_PLATFORM_WINDOWS and declare Windows-only APIs the console does not have, and format 64-bit integers with "I64d",
// which the C library's printf does not take. The console is its own platform: SDL_PLATFORM_XBOX_ORIGINAL, never
// SDL_PLATFORM_WINDOWS, SDL_PLATFORM_WIN32 or SDL_PLATFORM_GDK (those are the PC and the later Xbox consoles).

#ifndef SDL_platform_defines_h_
#define SDL_platform_defines_h_

// Defined when compiling for the original Xbox with XODK. SDL_GetPlatform() returns "Xbox".
#define SDL_PLATFORM_XBOX_ORIGINAL 1

// No MMX intrinsics through SDL_intrin.h: clang implements them with SSE2 instructions, which the Pentium III lacks.
// SSE stays on.
#ifndef SDL_DISABLE_MMX
#define SDL_DISABLE_MMX 1
#endif

#endif // SDL_platform_defines_h_
