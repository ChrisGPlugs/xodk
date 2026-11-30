// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <unistd.h>: picolibc's, plus the sysconf names for the memory and processor counts that ports ask for (as glibc and
// the BSDs have them; picolibc's names stop at 137). sysconf is in src/runtime/c/system_configuration.cpp.
#pragma once

#include_next <unistd.h>

#define _SC_PHYS_PAGES       1000
#define _SC_AVPHYS_PAGES     1001
#define _SC_NPROCESSORS_CONF 1002
#define _SC_NPROCESSORS_ONLN 1003
