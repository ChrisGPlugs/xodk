// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <time.h>: picolibc's, plus the MSVC CRT's locale-taking strftime.
#pragma once

#include_next <time.h>
#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t _strftime_l(char *text, size_t size, const char *format, const struct tm *time, _locale_t locale);

#ifdef __cplusplus
}
#endif
