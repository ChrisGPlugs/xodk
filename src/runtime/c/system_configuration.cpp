// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// POSIX sysconf for the values the console has: the page size, the memory in pages, one processor and the clock tick
// of times(). Every other name fails with EINVAL, as POSIX asks for a name the system does not know.

#include <errno.h>
#include "runtime/kernel/kernel.h"
#include <xodk/runtime/memory.hpp>
#include <time.h>
#include <unistd.h>

extern "C" long sysconf(int name)
{
    switch (name) {
    case _SC_PAGESIZE:
        return PAGE_SIZE;
    case _SC_PHYS_PAGES:
        return static_cast<long>(xodk::runtime::memory::GetTotalMemoryBytes() / PAGE_SIZE);
    case _SC_AVPHYS_PAGES:
        return static_cast<long>(xodk::runtime::memory::GetAvailableMemoryBytes() / PAGE_SIZE);
    case _SC_NPROCESSORS_CONF:
    case _SC_NPROCESSORS_ONLN:
        return 1;
    case _SC_CLK_TCK:
        return CLOCKS_PER_SEC;
    default:
        errno = EINVAL;
        return -1;
    }
}
