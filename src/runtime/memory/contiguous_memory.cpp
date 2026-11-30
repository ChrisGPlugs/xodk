// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Physically contiguous memory, from the kernel's contiguous allocator with the protection that sets the cache mode.

#include "runtime/kernel/kernel.h"
#include <xodk/runtime/memory.hpp>

namespace xodk::runtime::memory {

namespace {

ULONG ProtectionFor(CacheMode mode)
{
    switch (mode) {
    case CacheMode::CACHED:
        return PAGE_READWRITE;
    case CacheMode::UNCACHED:
        return PAGE_READWRITE | PAGE_NOCACHE;
    case CacheMode::WRITE_COMBINED:
        return PAGE_READWRITE | PAGE_WRITECOMBINE;
    }
    return PAGE_READWRITE;
}

}  // namespace

void *AllocateContiguous(size_t bytes, CacheMode mode, size_t alignment, uintptr_t highestAddress)
{
    return MmAllocateContiguousMemoryEx(bytes, 0, highestAddress, alignment, ProtectionFor(mode));
}

void FreeContiguous(void *block)
{
    if (block != nullptr)
        MmFreeContiguousMemory(block);
}

uintptr_t GetPhysicalAddress(const void *address)
{
    return MmGetPhysicalAddress(const_cast<void *>(address));
}

}  // namespace xodk::runtime::memory
