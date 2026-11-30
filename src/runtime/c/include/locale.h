// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <locale.h>: picolibc's, plus the MSVC CRT's locale objects (_locale_t and its functions), which Windows code and
// libc++'s Windows support use. A _locale_t is a pointer, as on Windows (null: no locale); it wraps one of picolibc's
// locales, which are small integers (src/runtime/c/msvc_names.cpp).
#pragma once

#include_next <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xodk_locale *_locale_t;

// _configthreadlocale's settings: whether setlocale changes the calling thread's locale or every thread's.
#define _ENABLE_PER_THREAD_LOCALE 0x1
#define _DISABLE_PER_THREAD_LOCALE 0x2

// A locale for category (LC_ALL, LC_CTYPE, ...) named name (src/runtime/c/msvc_names.cpp).
_locale_t _create_locale(int category, const char *name);
void _free_locale(_locale_t locale);
_locale_t _get_current_locale(void);
int _configthreadlocale(int setting);

#ifdef __cplusplus
}
#endif
