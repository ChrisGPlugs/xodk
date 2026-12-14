// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C library's heap under its standard names (malloc, free, calloc, realloc, memalign, ...): Doug Lea's malloc, built
// with its "dl" prefix (make/dlmalloc.mk), behind these. They add the profiler's record of each allocation and free
// while it records allocations (<xodk/profile/profile.hpp>, Settings::allocations), so that a capture can say where the
// memory a title never gives back was allocated: C++'s new and delete (libc++ calls malloc and free) and every library
// go through here. With nothing recording, a call costs one test of a flag more.

#include <malloc.h>
#include <stddef.h>
#include <xodk/profile/profile.hpp>

extern "C" {
void *dlmalloc(size_t bytes);
void dlfree(void *memory);
void *dlcalloc(size_t count, size_t bytes);
void *dlrealloc(void *memory, size_t bytes);
void *dlmemalign(size_t alignment, size_t bytes);
int dlposix_memalign(void **memory, size_t alignment, size_t bytes);
void *dlvalloc(size_t bytes);
void *dlpvalloc(size_t bytes);
struct mallinfo dlmallinfo(void);
int dlmallopt(int parameter, int value);
int dlmalloc_trim(size_t pad);
void dlmalloc_stats(void);
size_t dlmalloc_usable_size(const void *memory);
}

namespace {

namespace profile = xodk::profile;

// An allocation just made, recorded while the profiler records allocations.
void *Allocated(void *memory, size_t bytes)
{
    if (memory != nullptr && profile::RecordsAllocations()) [[unlikely]]
        profile::RecordAllocation(memory, bytes);
    return memory;
}

void Freeing(const void *memory)
{
    if (memory != nullptr && profile::RecordsAllocations()) [[unlikely]]
        profile::RecordFree(memory);
}

}  // namespace

extern "C" void *malloc(size_t bytes)
{
    return Allocated(dlmalloc(bytes), bytes);
}

extern "C" void free(void *memory)
{
    Freeing(memory);
    dlfree(memory);
}

extern "C" void *calloc(size_t count, size_t bytes)
{
    return Allocated(dlcalloc(count, bytes), count * bytes);
}

// A reallocation is the old block freed and a new one allocated, as the profiler counts them (the block may move).
extern "C" void *realloc(void *memory, size_t bytes)
{
    void *moved = dlrealloc(memory, bytes);
    if (moved != nullptr || bytes == 0)
        Freeing(memory);
    return Allocated(moved, bytes);
}

extern "C" void *memalign(size_t alignment, size_t bytes)
{
    return Allocated(dlmemalign(alignment, bytes), bytes);
}

extern "C" int posix_memalign(void **memory, size_t alignment, size_t bytes)
{
    int result = dlposix_memalign(memory, alignment, bytes);
    if (result == 0)
        Allocated(*memory, bytes);
    return result;
}

extern "C" void *valloc(size_t bytes)
{
    return Allocated(dlvalloc(bytes), bytes);
}

extern "C" void *pvalloc(size_t bytes)
{
    return Allocated(dlpvalloc(bytes), bytes);
}

extern "C" struct mallinfo mallinfo(void)
{
    return dlmallinfo();
}

extern "C" int mallopt(int parameter, int value)
{
    return dlmallopt(parameter, value);
}

extern "C" int malloc_trim(size_t pad)
{
    return dlmalloc_trim(pad);
}

extern "C" void malloc_stats(void)
{
    dlmalloc_stats();
}

extern "C" size_t malloc_usable_size(void *memory)
{
    return dlmalloc_usable_size(memory);
}
