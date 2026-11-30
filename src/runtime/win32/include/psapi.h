// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <psapi.h>: process status. A title is one image with no loadable modules to list, so EnumProcessModules reports
// none; libunwind then finds the image's unwind tables through the frames the C runtime registers.
#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL EnumProcessModules(HANDLE process, HMODULE *modules, DWORD size, LPDWORD needed);

#ifdef __cplusplus
}
#endif
