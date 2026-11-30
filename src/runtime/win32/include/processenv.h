// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The current directory (src/runtime/win32/paths.cpp), D:\ when the title starts. The C runtime's chdir and getcwd use
// it, and the wide file functions and the C runtime's file functions take relative paths from it.

#ifndef __PROCESSENV_H__
#define __PROCESSENV_H__

#include <windef.h>
#include <winnt.h>

#ifdef __cplusplus
extern "C" {
#endif

DWORD GetCurrentDirectoryA (DWORD nBufferLength, LPSTR lpBuffer);
DWORD GetCurrentDirectoryW (DWORD nBufferLength, LPWSTR lpBuffer);
BOOL SetCurrentDirectoryA (LPCSTR lpPathName);
BOOL SetCurrentDirectoryW (LPCWSTR lpPathName);

#ifndef UNICODE
#define GetCurrentDirectory GetCurrentDirectoryA
#define SetCurrentDirectory SetCurrentDirectoryA
#endif

#ifdef __cplusplus
}
#endif

#endif
