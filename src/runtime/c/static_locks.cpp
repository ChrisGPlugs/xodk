// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The static locks picolibc names (its sys/lock.h declares them as "struct __lock __lock_<name>"), zero-filled so that
// each is set up on first use (locks.cpp). picolibc's header is not included: it declares one of them outside its
// extern "C" block, which C++ would then mangle.

#include "runtime/c/locks.h"

extern "C" {
struct __lock __lock___sfp_recursive_mutex;
struct __lock __lock___atexit_recursive_mutex;
struct __lock __lock___at_quick_exit_mutex;
struct __lock __lock___malloc_recursive_mutex;
struct __lock __lock___env_recursive_mutex;
struct __lock __lock___tz_mutex;
struct __lock __lock___arc4random_mutex;
struct __lock __lock___libc_recursive_mutex;
}
