// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's timer: the performance counter (the processor's time-stamp counter) and delays on the kernel's
// KeDelayExecutionThread, in its 100 ns units.

extern "C" {
#include "SDL_internal.h"
}

#include <cstdint>
#include "runtime/kernel/kernel.h"
#include <windows.h>

#ifdef SDL_TIMER_XODK

extern "C" Uint64 SDL_GetPerformanceFrequency(void)
{
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return static_cast<Uint64>(frequency.QuadPart);
}

extern "C" Uint64 SDL_GetPerformanceCounter(void)
{
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return static_cast<Uint64>(counter.QuadPart);
}

extern "C" void SDL_SYS_DelayNS(Uint64 nanoseconds)
{
    LARGE_INTEGER interval;
    interval.QuadPart = -static_cast<int64_t>(nanoseconds / 100);
    KeDelayExecutionThread(KernelMode, FALSE, &interval);
}

#endif  // SDL_TIMER_XODK
