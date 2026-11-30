// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Memory the hardware reads by itself: physically contiguous blocks for the GPU, the audio processor and other devices
// that fetch with DMA (vertex and texture data, sound buffers). Everything else uses new, malloc and the C++ library.
// Also how much memory the console has and how much is free. The C API is <xodk/runtime/memory.h>.

#pragma once

#include <cstddef>
#include <cstdint>

namespace xodk::runtime::memory {

// How the CPU caches a block.
enum class CacheMode : uint32_t {
    CACHED = 0,         // like ordinary memory; flush it (or use WRITE_COMBINED) before a device reads it
    UNCACHED = 1,       // every access goes to memory
    WRITE_COMBINED = 2, // writes are gathered and sent in bursts: for data the CPU writes and a device reads
};

// The highest physical address the GPU's memory DMA objects reach (graphics::gpu::ALL_MEMORY_LIMIT): blocks for the GPU
// stay below it. It is also the default for every block, so any device can read one.
inline constexpr uintptr_t GPU_ADDRESS_LIMIT = 0x03FFAFFF;

// A physically contiguous block of bytes, aligned to alignment (a power of two, at least 4096) and below
// highestAddress, or null when there is no such block. Free it with FreeContiguous.
[[nodiscard]] void *AllocateContiguous(size_t bytes, CacheMode mode = CacheMode::CACHED, size_t alignment = 4096,
                                       uintptr_t highestAddress = GPU_ADDRESS_LIMIT);

// Frees a block from AllocateContiguous; null does nothing.
void FreeContiguous(void *block);

// The physical address a device is given for address, inside a block from AllocateContiguous.
[[nodiscard]] uintptr_t GetPhysicalAddress(const void *address);

// The console's memory in bytes: 64 MB on a retail console, 128 MB on a debug kit or an upgraded one.
[[nodiscard]] size_t GetTotalMemoryBytes();

// The bytes of memory not in use, by the title or the kernel.
[[nodiscard]] size_t GetAvailableMemoryBytes();

}  // namespace xodk::runtime::memory
