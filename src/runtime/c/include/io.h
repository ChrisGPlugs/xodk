// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <io.h>: the MSVC CRT's low-level files, on XODK's POSIX-named file functions (src/runtime/c/files.cpp).
#pragma once

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <wchar.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

// open's flags under their MSVC names; files are always binary.
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_RDWR O_RDWR
#define _O_APPEND O_APPEND
#define _O_CREAT O_CREAT
#define _O_TRUNC O_TRUNC
#define _O_EXCL O_EXCL
#define _O_BINARY 0
#define _O_TEXT 0
#define O_BINARY 0
#define O_TEXT 0

#define _open open
#define _read read
#define _write write
#define _close close
#define _lseek lseek
#define _isatty isatty
#define _fileno fileno
#define _access access
#define _unlink unlink
#define _dup dup
#define _dup2 dup2
#define _chsize ftruncate

// A 64-bit seek, and open with a wide-character path (converted to UTF-8).
long long _lseeki64(int descriptor, long long offset, int origin);
int _wopen(const wchar_t *path, int flags, ...);

// The Win32 handle behind a descriptor (-1 if there is none), and a descriptor for a handle.
intptr_t _get_osfhandle(int descriptor);
int _open_osfhandle(intptr_t handle, int flags);

// Finding files: _findfirst returns a search handle (-1 when nothing matches), _findnext 0 or -1.
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20
struct _finddata_t {
    unsigned attrib;
    time_t time_create;
    time_t time_access;
    time_t time_write;
    unsigned long size;
    char name[260];
};
intptr_t _findfirst(const char *pattern, struct _finddata_t *data);
int _findnext(intptr_t search, struct _finddata_t *data);
int _findclose(intptr_t search);

#ifdef __cplusplus
}
#endif
