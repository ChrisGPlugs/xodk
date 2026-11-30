// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Converting between UTF-16 and narrow text (src/runtime/win32/text_conversion.cpp). The console's narrow text and file
// names are UTF-8: CP_ACP and CP_OEMCP are UTF-8, as CP_UTF8 is; other code pages fail with ERROR_INVALID_PARAMETER.

#ifndef __STRINGAPISET_H__
#define __STRINGAPISET_H__

#include <windef.h>
#include <winnt.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP_ACP   0
#define CP_OEMCP 1
#define CP_UTF8  65001

// Input that is not UTF-8 (MultiByteToWideChar) or not UTF-16 (WideCharToMultiByte) fails with
// ERROR_NO_UNICODE_TRANSLATION, where without the flag U+FFFD takes its place.
#define MB_ERR_INVALID_CHARS 0x00000008
#define WC_ERR_INVALID_CHARS 0x00000080

int MultiByteToWideChar (UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, int cbMultiByte, LPWSTR lpWideCharStr, int cchWideChar);

// lpDefaultChar must be null (UTF-8 has no default character); *lpUsedDefaultChar, when given, says whether U+FFFD took
// the place of an unpaired surrogate.
int WideCharToMultiByte (UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar, LPSTR lpMultiByteStr, int cbMultiByte,
                         LPCSTR lpDefaultChar, LPBOOL lpUsedDefaultChar);

#ifdef __cplusplus
}
#endif

#endif
