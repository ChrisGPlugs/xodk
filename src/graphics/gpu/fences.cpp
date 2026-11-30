// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Fences: the 3D engine's back-end semaphore release (NV097_BACK_END_WRITE_SEMAPHORE_RELEASE) writes a value to memory
// once all rendering before it is done. The driver binds the semaphore DMA object to an uncached word (dmaBuffer8, offset
// 0) and releases an increasing count into it; a fence has passed when the word has reached it. The FIFO's reference
// counter and semaphores would also do, but xemu does not emulate them, so XODK uses the 3D engine's release.

#include "graphics/gpu/driver.h"

#include <xodk/debug/screen.hpp>
#include <windows.h>

namespace xodk::graphics::gpu {

namespace {

// Words a fence takes in the push buffer.
constexpr size_t FENCE_WORDS = 4;

// The value the GPU wrote last.
uint32_t PassedFence()
{
    return *static_cast<volatile uint32_t *>(driver.dmaBuffer8);
}

}  // namespace

uint32_t InsertFence()
{
    uint32_t fence = driver.lastFence + 1;
    // 0 means "no fence": the count skips it when it wraps.
    if (fence == 0)
        fence = 1;
    PushBuffer push = Reserve(FENCE_WORDS);
    push.Method(NV097_SET_SEMAPHORE_OFFSET, 0).Method(NV097_BACK_END_WRITE_SEMAPHORE_RELEASE, fence);
    EndPush(push);
    driver.lastFence = fence;
    return fence;
}

bool HasPassed(uint32_t fence)
{
    if (!driver.running)
        return true;
    // Fences closer than half the count apart compare correctly across the wrap.
    return static_cast<int32_t>(PassedFence() - fence) >= 0;
}

bool WaitForFence(uint32_t fence, uint32_t timeoutMilliseconds)
{
    uint32_t started = KeTickCount;
    while (!HasPassed(fence)) {
        if (KeTickCount - started >= timeoutMilliseconds)
            return false;
        // The fence is written by the GPU; another thread may run meanwhile.
        SwitchToThread();
    }
    // Memory freed with FreeMemoryAfter up to this fence goes back to the heap (and empty regions to the system) now,
    // not at the next allocation or frame.
    CollectFreedMemory();
    return true;
}

uint32_t GetLastFence()
{
    return driver.lastFence;
}

}  // namespace xodk::graphics::gpu
