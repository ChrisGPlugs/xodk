// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <stdlib.h>: picolibc's, plus the MSVC CRT's names Windows code uses, the locale-taking ones implemented in
// src/runtime/c/msvc_names.cpp.
#pragma once

// The C11 Annex K functions (strerror_s, ...) and errno_t, which the MSVC CRT always declares.
#ifndef __STDC_WANT_LIB_EXT1__
#define __STDC_WANT_LIB_EXT1__ 1
#endif
#include_next <stdlib.h>
#include <errno.h>
#include <locale.h>
// memalign, as picolibc declares it.
#include <malloc.h>

#ifdef __cplusplus
extern "C" {
#endif

double _strtod_l(const char *text, char **end, _locale_t locale);

float _strtof_l(const char *text, char **end, _locale_t locale);

long double _strtold_l(const char *text, char **end, _locale_t locale);

long long _strtoi64_l(const char *text, char **end, int base, _locale_t locale);

unsigned long long _strtoui64_l(const char *text, char **end, int base, _locale_t locale);

static __inline__ long long _strtoi64(const char *text, char **end, int base)
{
    return strtoll(text, end, base);
}

static __inline__ unsigned long long _strtoui64(const char *text, char **end, int base)
{
    return strtoull(text, end, base);
}

// The MSVC CRT's aligned allocations, which it declares in <stdlib.h> as well as <malloc.h>. Aligned blocks come from the
// heap's memalign, so _aligned_free is free.

static __inline__ void *_aligned_malloc(size_t size, size_t alignment)
{
    return memalign(alignment, size);
}

static __inline__ void _aligned_free(void *block)
{
    free(block);
}

// mbtowc for a locale (src/runtime/c/msvc_names.cpp).
int _mbtowc_l(wchar_t *character, const char *text, size_t length, _locale_t locale);

// The longest multibyte character in locale.
int ___mb_cur_max_l_func(_locale_t locale);

// A random number from the processor's time stamp counter and the kernel's clocks, mixed
// (src/runtime/c/msvc_names.cpp). Not cryptographic: the console has no entropy source.
errno_t rand_s(unsigned int *number);

#ifdef __cplusplus
}
#endif
