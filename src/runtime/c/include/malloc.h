// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <malloc.h>: picolibc's, plus the MSVC CRT's stack allocations; its aligned allocations are in <stdlib.h>.
#pragma once

#include_next <malloc.h>
#include <alloca.h>
#include <stdlib.h>

#define _alloca(size) __builtin_alloca(size)
#define _malloca(size) __builtin_alloca(size)
#define _freea(block) ((void)(block))
