// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// Fiber-local and thread-local storage slots (FlsAlloc, TlsAlloc and the rest; the console has no fibers, so the two are
// the same). Each thread's values are in a thread-local node; the nodes of all running threads are kept in a list so
// that FlsFree can destroy every thread's value of a slot, and a thread's values are destroyed when it ends.

#include "runtime/win32/win32.h"

#include <cstdint>
#include "runtime/kernel/kernel.h"
#include <windows.h>

namespace xodk::runtime::win32 {

namespace {

constexpr DWORD SLOTS_PER_WORD = 32;
constexpr DWORD SLOT_WORDS = FLS_MAXIMUM_AVAILABLE / SLOTS_PER_WORD;

// One thread's values, linked into the list of running threads.
struct ThreadValues {
    LIST_ENTRY link;
    PVOID values[FLS_MAXIMUM_AVAILABLE];
};

// Guards the slot table and the thread list.
CRITICAL_SECTION slotLock;
LIST_ENTRY runningThreads;
// A set bit is an allocated slot.
uint32_t allocatedSlots[SLOT_WORDS];
PFLS_CALLBACK_FUNCTION destructors[FLS_MAXIMUM_AVAILABLE];
thread_local ThreadValues threadValues;

bool IsAllocated(DWORD slot)
{
    return (allocatedSlots[slot / SLOTS_PER_WORD] & (1u << (slot % SLOTS_PER_WORD))) != 0;
}

// Sets up the lock and the list before any thread starts: an early initializer (start_up.cpp).
void InitializeSlots()
{
    InitializeCriticalSection(&slotLock);
    InitializeListHead(&runningThreads);
}

__attribute__((section(".CRT$XXT"), used)) void (*const initializeSlots)() = InitializeSlots;

}  // namespace

void RegisterFiberStorageThread()
{
    EnterCriticalSection(&slotLock);
    InsertTailList(&runningThreads, &threadValues.link);
    LeaveCriticalSection(&slotLock);
}

void UnregisterFiberStorageThread()
{
    EnterCriticalSection(&slotLock);
    RemoveEntryList(&threadValues.link);
    for (DWORD slot = 0; slot < FLS_MAXIMUM_AVAILABLE; slot++) {
        if (!IsAllocated(slot))
            continue;
        if (destructors[slot] != nullptr && threadValues.values[slot] != nullptr)
            destructors[slot](threadValues.values[slot]);
    }
    LeaveCriticalSection(&slotLock);
}

}  // namespace xodk::runtime::win32

using namespace xodk::runtime::win32;

extern "C" DWORD FlsAlloc(PFLS_CALLBACK_FUNCTION destructor)
{
    DWORD slot = FLS_OUT_OF_INDEXES;
    EnterCriticalSection(&slotLock);
    for (DWORD word = 0; word < SLOT_WORDS; word++) {
        if (allocatedSlots[word] == UINT32_MAX)
            continue;
        DWORD bit = __builtin_ctz(~allocatedSlots[word]);
        allocatedSlots[word] |= 1u << bit;
        slot = word * SLOTS_PER_WORD + bit;
        destructors[slot] = destructor;
        break;
    }
    LeaveCriticalSection(&slotLock);
    return slot;
}

// Destroys every running thread's value of the slot, as Windows does, then frees it.
extern "C" BOOL FlsFree(DWORD slot)
{
    if (slot >= FLS_MAXIMUM_AVAILABLE) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    EnterCriticalSection(&slotLock);
    if (!IsAllocated(slot)) {
        LeaveCriticalSection(&slotLock);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    allocatedSlots[slot / SLOTS_PER_WORD] &= ~(1u << (slot % SLOTS_PER_WORD));
    if (destructors[slot] != nullptr) {
        for (PLIST_ENTRY entry = runningThreads.Flink; entry != &runningThreads; entry = entry->Flink) {
            ThreadValues *thread = CONTAINING_RECORD(entry, ThreadValues, link);
            if (thread->values[slot] != nullptr)
                destructors[slot](thread->values[slot]);
        }
    }
    destructors[slot] = nullptr;
    LeaveCriticalSection(&slotLock);
    return TRUE;
}

extern "C" PVOID FlsGetValue(DWORD slot)
{
    if (slot >= FLS_MAXIMUM_AVAILABLE) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    return threadValues.values[slot];
}

extern "C" BOOL FlsSetValue(DWORD slot, PVOID value)
{
    if (slot >= FLS_MAXIMUM_AVAILABLE) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    threadValues.values[slot] = value;
    return TRUE;
}

extern "C" DWORD TlsAlloc()
{
    return FlsAlloc(nullptr);
}

extern "C" BOOL TlsFree(DWORD slot)
{
    return FlsFree(slot);
}

extern "C" LPVOID TlsGetValue(DWORD slot)
{
    return FlsGetValue(slot);
}

extern "C" BOOL TlsSetValue(DWORD slot, LPVOID value)
{
    return FlsSetValue(slot, value);
}
