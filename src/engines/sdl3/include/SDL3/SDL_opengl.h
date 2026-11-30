// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's OpenGL header on the console: XODK's <GL/gl.h> (Mesa's gl.h with Khronos' glext.h, src/engines/opengl/include),
// shipped in place of SDL's copy of them. SDL's copy would include <windows.h> for APIENTRY, as the compiler defines
// _WIN32, and titles have no <windows.h>; XODK's header sets APIENTRY itself, and SDL's library and titles see the same
// declarations. NO_SDL_GLEXT changes nothing: <GL/gl.h> always includes <GL/glext.h>.

#ifndef SDL_opengl_h_
#define SDL_opengl_h_

#include <SDL3/SDL_platform.h>
#include <GL/gl.h>

#endif // SDL_opengl_h_
