// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/runtime/memory.hpp>: physically contiguous memory for devices, and the console's memory sizes.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_runtime_cache_mode {
    XODK_RUNTIME_CACHE_MODE_CACHED = 0,
    XODK_RUNTIME_CACHE_MODE_UNCACHED = 1,
    XODK_RUNTIME_CACHE_MODE_WRITE_COMBINED = 2,
} xodk_runtime_cache_mode;

#define XODK_RUNTIME_GPU_ADDRESS_LIMIT 0x03FFAFFFu

void *xodk_runtime_allocate_contiguous(size_t bytes, xodk_runtime_cache_mode mode, size_t alignment, uintptr_t highest_address);
void xodk_runtime_free_contiguous(void *block);
uintptr_t xodk_runtime_get_physical_address(const void *address);
size_t xodk_runtime_get_total_memory_bytes(void);
size_t xodk_runtime_get_available_memory_bytes(void);

#ifdef __cplusplus
}
#endif
