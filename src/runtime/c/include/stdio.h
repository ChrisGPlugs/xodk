// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <stdio.h>: picolibc's, plus the MSVC CRT's names Windows code uses.
#pragma once

#include_next <stdio.h>
#include <locale.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// sscanf for a locale (src/runtime/c/msvc_names.cpp).
int _sscanf_l(const char *text, const char *format, _locale_t locale, ...);

#define _snprintf snprintf
#define _vsnprintf vsnprintf

// fopen with a wide-character path and mode, converted to UTF-8 (src/runtime/c/files.cpp).
FILE *_wfopen(const wchar_t *path, const wchar_t *mode);

// 64-bit seeks: off_t is 64 bits.
#define _fseeki64 fseeko
#define _ftelli64 ftello

#ifdef __cplusplus
}
#endif
