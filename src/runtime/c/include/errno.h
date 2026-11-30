// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <errno.h>: picolibc's, with errno_t (C11 Annex K), which the MSVC CRT declares for every program.
#pragma once

#ifndef __STDC_WANT_LIB_EXT1__
#define __STDC_WANT_LIB_EXT1__ 1
#endif
#include_next <errno.h>
