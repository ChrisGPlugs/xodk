// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// What SDL's Windows and joystick code expects from the platform beyond the backends: setting SDL's error from a Win32
// error, module handles (kernel32.dll is XODK's Win32 layer; nothing else is loadable), and Steam's virtual gamepads
// (none on the console).

extern "C" {
#include "SDL_internal.h"
#include <../src/joystick/SDL_steam_virtual_gamepad.h>
}

#include <windows.h>

extern "C" bool WIN_SetError(const char *prefix)
{
    SDL_SetError("Error: %s: Code: %lu", prefix != nullptr ? prefix : "", GetLastError());
    return false;
}

// kernel32.dll is XODK's Win32 layer: SDL's thread code finds its slim reader/writer locks and condition variables there.
extern "C" HMODULE GetModuleHandle(LPCSTR name)
{
    return GetModuleHandleA(name);
}

extern "C" void SDL_InitSteamVirtualGamepadInfo(void)
{
    // No Steam: nothing to set up.
}

extern "C" bool SDL_SteamVirtualGamepadEnabled(void)
{
    return false;
}

extern "C" void SDL_QuitSteamVirtualGamepadInfo(void)
{
    // No Steam: nothing to release.
}

extern "C" const SDL_SteamVirtualGamepadInfo *SDL_GetSteamVirtualGamepadInfo(int)
{
    return nullptr;
}

extern "C" bool SDL_UpdateSteamVirtualGamepadInfo(void)
{
    return false;
}
