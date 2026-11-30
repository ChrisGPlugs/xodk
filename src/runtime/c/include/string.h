// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <string.h>: picolibc's, plus the MSVC CRT's names Windows code uses, the locale-taking ones implemented in
// src/runtime/c/msvc_names.cpp.
#pragma once

// The C11 Annex K functions (strerror_s, ...) and errno_t, which the MSVC CRT always declares.
#ifndef __STDC_WANT_LIB_EXT1__
#define __STDC_WANT_LIB_EXT1__ 1
#endif
#include_next <string.h>
#include <locale.h>
#include <strings.h>

#ifdef __cplusplus
extern "C" {
#endif

int _strcoll_l(const char *first, const char *second, _locale_t locale);

size_t _strxfrm_l(char *destination, const char *source, size_t length, _locale_t locale);

static __inline__ char *_strdup(const char *text)
{
    return strdup(text);
}

static __inline__ int _stricmp(const char *first, const char *second)
{
    return strcasecmp(first, second);
}

static __inline__ int _strnicmp(const char *first, const char *second, size_t length)
{
    return strncasecmp(first, second, length);
}

#ifdef __cplusplus
}
#endif
