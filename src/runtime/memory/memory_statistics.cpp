// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's memory sizes, from the kernel's memory statistics (MmQueryStatistics).

#include "runtime/kernel/kernel.h"
#include <xodk/runtime/memory.hpp>

namespace xodk::runtime::memory {

namespace {

// The kernel's statistics, or all zero if it cannot give them.
MM_STATISTICS QueryStatistics()
{
    MM_STATISTICS statistics = {};
    statistics.Length = sizeof(statistics);
    if (!NT_SUCCESS(MmQueryStatistics(&statistics)))
        return MM_STATISTICS{};
    return statistics;
}

}  // namespace

size_t GetTotalMemoryBytes()
{
    return static_cast<size_t>(QueryStatistics().TotalPhysicalPages) * PAGE_SIZE;
}

size_t GetAvailableMemoryBytes()
{
    return static_cast<size_t>(QueryStatistics().AvailablePages) * PAGE_SIZE;
}

}  // namespace xodk::runtime::memory
