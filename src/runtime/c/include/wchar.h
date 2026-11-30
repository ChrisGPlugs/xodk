// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <wchar.h>: picolibc's, plus the MSVC CRT's names Windows code uses. wchar_t is 16 bits, as on Windows.
#pragma once

// The C11 Annex K functions (strerror_s, ...) and errno_t, which the MSVC CRT always declares.
#ifndef __STDC_WANT_LIB_EXT1__
#define __STDC_WANT_LIB_EXT1__ 1
#endif
#include_next <wchar.h>
#include <errno.h>
#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

int _wcscoll_l(const wchar_t *first, const wchar_t *second, _locale_t locale);

size_t _wcsxfrm_l(wchar_t *destination, const wchar_t *source, size_t length, _locale_t locale);

// wcrtomb with the size of the destination checked (src/runtime/c/msvc_names.cpp).
errno_t wcrtomb_s(size_t *written, char *destination, size_t size, wchar_t character, mbstate_t *state);

#ifdef __cplusplus
}
#endif
