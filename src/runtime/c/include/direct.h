// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <direct.h>: the MSVC CRT's directory functions, on XODK's POSIX-named ones (src/runtime/c/files.cpp). The
// current directory starts as D:\, the title's own folder.
#pragma once

#include <sys/stat.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

#define _mkdir(path) mkdir((path), 0777)
#define _rmdir rmdir
#define _chdir chdir
#define _getcwd getcwd

// The current drive, 1 for A: to 26 for Z:, and changing it (to its root).
int _getdrive(void);
int _chdrive(int drive);

#ifdef __cplusplus
}
#endif
