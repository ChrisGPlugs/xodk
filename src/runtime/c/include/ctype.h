// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <ctype.h>: picolibc's, plus the MSVC CRT's locale-taking names, implemented in src/runtime/c/msvc_names.cpp.
#pragma once

#include_next <ctype.h>
#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

// The MSVC CRT's character class bits (Microsoft's documented values), and its table of them for the 256 byte values
// of the "C" locale (src/runtime/c/msvc_names.cpp).
#define _UPPER 0x0001
#define _LOWER 0x0002
#define _DIGIT 0x0004
#define _SPACE 0x0008
#define _PUNCT 0x0010
#define _CONTROL 0x0020
#define _BLANK 0x0040
#define _HEX 0x0080
#define _ALPHA (0x0100 | _UPPER | _LOWER)
const unsigned short *__pctype_func(void);

int _isdigit_l(int c, _locale_t locale);

int _islower_l(int c, _locale_t locale);

int _isupper_l(int c, _locale_t locale);

int _isxdigit_l(int c, _locale_t locale);

int _tolower_l(int c, _locale_t locale);

int _toupper_l(int c, _locale_t locale);

#ifdef __cplusplus
}
#endif
