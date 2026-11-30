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

// Releases a whole mapping, or decommits a range of one: the heap returns a segment, or the tail of one, this way.
extern "C" int munmap(void *address, size_t length)
{
    if (address == nullptr || length == 0) {
        errno = EINVAL;
        return -1;
    }
    void *base = address;
    SIZE_T size = 0;
    if (NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_RELEASE)))
        return 0;
    base = address;
    size = length;
    if (NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT)))
        return 0;
    errno = EINVAL;
    return -1;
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
