// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <intrin.h>: the x86 intrinsics plus the MSVC-named ones Windows code uses, for XODK's GNU-ABI target, where clang's
// own <intrin.h> leaves the header to the platform (as MinGW-w64 provides one). Each MSVC name is written on the
// corresponding GCC/clang builtin; the semantics follow Microsoft's public documentation of the intrinsic.
#pragma once

#include <x86intrin.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XODK_INTRINSIC static __inline__ __attribute__((__always_inline__, __nodebug__))

// Bit scans: the index of the lowest (or highest) set bit; returns 0 when mask is 0.
XODK_INTRINSIC unsigned char _BitScanForward(unsigned long *index, unsigned long mask)
{
    if (mask == 0)
        return 0;
    *index = (unsigned long)__builtin_ctzl(mask);
    return 1;
}

XODK_INTRINSIC unsigned char _BitScanReverse(unsigned long *index, unsigned long mask)
{
    if (mask == 0)
        return 0;
    *index = 31 - (unsigned long)__builtin_clzl(mask);
    return 1;
}

// Byte order.
XODK_INTRINSIC unsigned short _byteswap_ushort(unsigned short value)
{
    return __builtin_bswap16(value);
}

XODK_INTRINSIC unsigned long _byteswap_ulong(unsigned long value)
{
    return __builtin_bswap32(value);
}

XODK_INTRINSIC unsigned long long _byteswap_uint64(unsigned long long value)
{
    return __builtin_bswap64(value);
}

// Interlocked operations (full barriers), returning the value before (Exchange, CompareExchange, ExchangeAdd) or
// after (Increment, Decrement) the operation, as MSVC's do.
XODK_INTRINSIC long _InterlockedIncrement(long volatile *addend)
{
    return __atomic_add_fetch(addend, 1, __ATOMIC_SEQ_CST);
}

XODK_INTRINSIC long _InterlockedDecrement(long volatile *addend)
{
    return __atomic_sub_fetch(addend, 1, __ATOMIC_SEQ_CST);
}

XODK_INTRINSIC long _InterlockedExchange(long volatile *target, long value)
{
    return __atomic_exchange_n(target, value, __ATOMIC_SEQ_CST);
}

XODK_INTRINSIC long _InterlockedExchangeAdd(long volatile *addend, long value)
{
    return __atomic_fetch_add(addend, value, __ATOMIC_SEQ_CST);
}

XODK_INTRINSIC long _InterlockedCompareExchange(long volatile *destination, long exchange, long comparand)
{
    __atomic_compare_exchange_n(destination, &comparand, exchange, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comparand;
}

// Barriers and the debugger.
XODK_INTRINSIC void _ReadWriteBarrier(void)
{
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
}

XODK_INTRINSIC void __debugbreak(void)
{
    __asm__ __volatile__("int3");
}

// CPUID: info receives EAX, EBX, ECX and EDX for the leaf.
XODK_INTRINSIC void __cpuid(int info[4], int leaf)
{
    __asm__ __volatile__("cpuid" : "=a"(info[0]), "=b"(info[1]), "=c"(info[2]), "=d"(info[3]) : "a"(leaf), "c"(0));
}

// Model-specific registers (ring 0, which titles run in).
XODK_INTRINSIC unsigned long long __readmsr(unsigned long reg)
{
    unsigned long low;
    unsigned long high;
    __asm__ __volatile__("rdmsr" : "=a"(low), "=d"(high) : "c"(reg));
    return ((unsigned long long)high << 32) | low;
}

#undef XODK_INTRINSIC

#ifdef __cplusplus
}
#endif
