// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Control codes for devices (src/runtime/win32/wide_files.cpp). The console's file systems have no reparse points, and
// XODK passes no control code on to a driver: DeviceIoControl fails with ERROR_NOT_SUPPORTED.

#ifndef __IOAPISET_H__
#define __IOAPISET_H__

#include <minwinbase.h>
#include <windef.h>
#include <winnt.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL DeviceIoControl (HANDLE hDevice, DWORD dwIoControlCode, LPVOID lpInBuffer, DWORD nInBufferSize, LPVOID lpOutBuffer, DWORD nOutBufferSize,
                      LPDWORD lpBytesReturned, LPOVERLAPPED lpOverlapped);

#ifdef __cplusplus
}
#endif

#endif
