// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The lock behind picolibc's _LOCK_T (locks.cpp, static_locks.cpp): a kernel critical section, set up on first use.
#pragma once

#include "runtime/kernel/kernel.h"

// state: 0 not set up yet, 1 being set up by some thread, 2 ready.
struct __lock {
    LONG state;
    RTL_CRITICAL_SECTION section;
};
