// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The POSIX memory-mapping calls on the kernel's virtual memory: anonymous mappings for the heap (dlmalloc takes its
// memory this way) and for ports, sched_yield, and the wait of dlmalloc's
// spin lock. There are no files to map on the console's memory model in a title, so a file mapping fails with ENODEV.
//
// dlmalloc calls mmap and munmap with its lock held, so they call the kernel directly rather than VirtualAlloc and
// VirtualFree, which set the thread's last error on failure (munmap's first try fails for part of a mapping). A
// thread-local variable's first use on a thread allocates (src/runtime/c/emulated_tls.cpp) and waited for the heap lock
// its own thread held when the system ran out of memory (2026-11-27, xemu: a texture upload that found no memory hung
// the title); each thread's errno, which mmap does set, is made when the thread starts (src/runtime/win32/threads.cpp).

#include "runtime/kernel/kernel.h"
#include <cstdint>
#include <errno.h>
#include <sched.h>
#include <sys/mman.h>
#include <windows.h>

namespace xodk::runtime::c {

namespace {

// The Win32 page protection for a POSIX one.
DWORD ProtectionOf(int protection)
{
    bool writable = (protection & PROT_WRITE) != 0;
    bool executable = (protection & PROT_EXEC) != 0;
    if (protection == PROT_NONE)
        return PAGE_NOACCESS;
    if (executable)
        return writable ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
    return writable ? PAGE_READWRITE : PAGE_READONLY;
}

}  // namespace

}  // namespace xodk::runtime::c

// An anonymous mapping of length bytes, zero-filled, at an address the system picks; address is only a hint and is
// ignored.
extern "C" void *mmap(void *, size_t length, int protection, int flags, int descriptor, off_t)
{
    if ((flags & MAP_ANONYMOUS) == 0 || descriptor != -1) {
        errno = ENODEV;
        return MAP_FAILED;
    }
    if (length == 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    void *mapping = nullptr;
    SIZE_T size = length;
    if (!NT_SUCCESS(NtAllocateVirtualMemory(&mapping, 0, &size, MEM_RESERVE | MEM_COMMIT, xodk::runtime::c::ProtectionOf(protection)))) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    return mapping;
}

namespace xodk::runtime::c {

namespace {

// Where the allocation that holds address ends: its regions (runs of pages in one state) follow each other until the
// next allocation or free memory. Null when address is not in an allocation.
uint8_t *AllocationEnd(uint8_t *address, void **allocationBase)
{
    MEMORY_BASIC_INFORMATION information;
    if (!NT_SUCCESS(NtQueryVirtualMemory(address, &information)) || information.State == MEM_FREE)
        return nullptr;
    *allocationBase = information.AllocationBase;
    uint8_t *cursor = static_cast<uint8_t *>(information.BaseAddress) + information.RegionSize;
    while (NT_SUCCESS(NtQueryVirtualMemory(cursor, &information)) && information.State != MEM_FREE &&
           information.AllocationBase == *allocationBase) {
        cursor = static_cast<uint8_t *>(information.BaseAddress) + information.RegionSize;
    }
    return cursor;
}

}  // namespace

}  // namespace xodk::runtime::c

// Gives back the pages of a range: each allocation that lies wholly inside it is released, the part of one it covers only
// partly is decommitted. dlmalloc joins mappings that lie end to end into one segment and returns the segment (or its
// tail) with one munmap over all of them, as POSIX allows; the kernel releases one allocation per call, so a single
// release kept every mapping after the first committed while the heap counted it as given back.
extern "C" int munmap(void *address, size_t length)
{
    if (address == nullptr || length == 0) {
        errno = EINVAL;
        return -1;
    }
    auto *cursor = static_cast<uint8_t *>(address);
    uint8_t *end = cursor + length;
    while (cursor < end) {
        void *allocationBase = nullptr;
        uint8_t *allocationEnd = xodk::runtime::c::AllocationEnd(cursor, &allocationBase);
        if (allocationEnd == nullptr) {
            errno = EINVAL;
            return -1;
        }
        void *base = cursor;
        SIZE_T size = 0;
        if (allocationBase == cursor && allocationEnd <= end) {
            if (!NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_RELEASE))) {
                errno = EINVAL;
                return -1;
            }
        } else {
            uint8_t *partEnd = allocationEnd < end ? allocationEnd : end;
            size = static_cast<SIZE_T>(partEnd - cursor);
            if (!NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT))) {
                errno = EINVAL;
                return -1;
            }
            allocationEnd = partEnd;
        }
        cursor = allocationEnd;
    }
    return 0;
}

extern "C" int sched_yield(void)
{
    SwitchToThread();
    return 0;
}

// dlmalloc's spin lock calls this (make/dlmalloc.mk names it its sched_yield) after 63 tries at a held lock. It
// sleeps a millisecond rather than yielding: a yield lets only threads of the same priority or higher run, so a
// thread waiting for the heap while a lower-priority one holds it would spin forever and the holder never run (a
// loading thread at low priority and the title's main thread hung so).
extern "C" int xodk_runtime_wait_for_heap_lock(void)
{
    Sleep(1);
    return 0;
}
