// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <wctype.h>: picolibc's, plus the MSVC CRT's locale-taking names, implemented in src/runtime/c/msvc_names.cpp.
#pragma once

#include_next <wctype.h>
#include <locale.h>

#ifdef __cplusplus
extern "C" {
#endif

int _iswalpha_l(wint_t c, _locale_t locale);
int _iswcntrl_l(wint_t c, _locale_t locale);
int _iswdigit_l(wint_t c, _locale_t locale);
int _iswlower_l(wint_t c, _locale_t locale);
int _iswprint_l(wint_t c, _locale_t locale);
int _iswpunct_l(wint_t c, _locale_t locale);
int _iswspace_l(wint_t c, _locale_t locale);
int _iswupper_l(wint_t c, _locale_t locale);
int _iswxdigit_l(wint_t c, _locale_t locale);

int _iswctype_l(wint_t c, wctype_t type, _locale_t locale);

wint_t _towlower_l(wint_t c, _locale_t locale);

wint_t _towupper_l(wint_t c, _locale_t locale);

#ifdef __cplusplus
}
#endif
