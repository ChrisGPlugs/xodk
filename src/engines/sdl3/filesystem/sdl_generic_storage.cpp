// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's generic storage (SDL_OpenFileStorage, SDL_OpenTitleStorage, and the user storage sdl_storage.cpp builds on),
// built from SDL's own source with the path rules SDL gives Windows: the console's paths are Windows paths, with drive
// letters ("E:\UDATA\...") and '\' separators. SDL takes "E:\..." as a full path only on Windows; elsewhere it is relative
// and SDL_OpenFileStorage put the current directory before it ("D:\E:\UDATA\..."). SDL_PLATFORM_WINDOWS is defined for
// this source alone, after SDL's headers, so it changes only the storage's path rules: a drive path or a path starting
// with '\' or '/' is full, '\' ends a folder as '/' does, and an empty path is "C:/". sdl3.mk builds this in place of
// SDL's SDL_genericstorage.c, so SDL's sources stay unchanged.

extern "C" {
#include "SDL_internal.h"

#define SDL_PLATFORM_WINDOWS 1
#include <../src/storage/generic/SDL_genericstorage.c>
#undef SDL_PLATFORM_WINDOWS
}
