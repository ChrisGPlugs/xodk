// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The interlocked operations winnt.h declares as functions (the 32-bit ones are kernel exports).

#include "runtime/kernel/kernel.h"
#include <winnt.h>

// The Pentium III has no 64-bit exchange; cmpxchg8b is retried until the value it compared against was current.
extern "C" LONG64 InterlockedExchange64(LONG64 volatile *target, LONG64 value)
{
    LARGE_INTEGER previous;
    previous.QuadPart = *target;
    LARGE_INTEGER replacement;
    replacement.QuadPart = value;
    __asm__ __volatile__("1:\n"
                         "lock cmpxchg8b (%2)\n"
                         "jnz 1b\n"
                         : "+a"(previous.LowPart), "+d"(previous.HighPart)
                         : "r"(target), "b"(replacement.LowPart), "c"(replacement.HighPart)
                         : "memory", "cc");
    return previous.QuadPart;
}

extern "C" PVOID InterlockedExchangePointer(PVOID volatile *target, PVOID value)
{
    return reinterpret_cast<PVOID>(InterlockedExchange(reinterpret_cast<LONG volatile *>(target), reinterpret_cast<LONG>(value)));
}

extern "C" PVOID InterlockedCompareExchangePointer(PVOID volatile *destination, PVOID exchange, PVOID comparand)
{
    return reinterpret_cast<PVOID>(InterlockedCompareExchange(reinterpret_cast<LONG volatile *>(destination), reinterpret_cast<LONG>(exchange),
                                                              reinterpret_cast<LONG>(comparand)));
}
