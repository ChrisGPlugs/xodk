// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Thread-local variables for the compiler's emulated TLS (make/toolchain.mk passes -femulated-tls): every access to a
// thread_local, _Thread_local or __thread variable calls __emutls_get_address with the variable's control object, and
// gets the calling thread's copy. The native form cannot be used: MinGW's native TLS reads the NT TEB at fs:0x2C, which on
// the Xbox is not a TLS pointer.
//
// Each variable gets an index the first time any thread uses it. Each thread keeps a table of its copies, indexed so,
// in its one native thread-local word (thread_local_storage.s), which the kernel keeps for each thread in the block
// KTHREAD's TlsData points at. A thread's copies are freed when it ends, through a fiber-local storage callback.
//
// A copy or table the heap has no memory for comes from a small reserve instead, never freed: a thread's first use of a
// variable cannot fail (the compiler's code takes the copy as given), and when memory runs out a thread's first
// exception, std::bad_alloc, needs one (libc++abi keeps a thread's exception state in a thread_local).

#include "runtime/kernel/kernel.h"
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// The compiler's control object of one variable (the layout GCC's and compiler-rt's emutls use).
struct __emutls_control {
    size_t size;
    size_t align;
    union {
        uintptr_t index;
        void *address;
    } object;
    void *value;
};

// The thread's word in the TLS template (thread_local_storage.s) and the template's start.
extern "C" char xodk_emulated_tls_table;
extern "C" char _tls_start;

namespace {

// A thread's copies: count slots, indexed by variable index minus one.
struct ThreadTable {
    size_t count;
    void *copies[];
};

// The last index handed out; 0 means a variable has none yet.
uintptr_t lastIndex;
LONG indexLock;

// The fiber-local slot whose callback frees a thread's table when it ends.
DWORD exitSlot = FLS_OUT_OF_INDEXES;

// The reserve for copies and tables the heap has no memory for, and how much of it is handed out.
constexpr size_t RESERVE_BYTES = 16 * 1024;
alignas(16) unsigned char reserve[RESERVE_BYTES];
size_t reserveUsed;
LONG reserveLock;

void Lock(LONG *lock)
{
    while (__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE) != 0) {
        // The holder only hands out an index, a slot or reserve memory.
        NtYieldExecution();
    }
}

void Unlock(LONG *lock)
{
    __atomic_store_n(lock, 0, __ATOMIC_RELEASE);
}

// bytes of the reserve at alignment (a power of two), or null when it is used up.
void *TakeFromReserve(size_t bytes, size_t alignment)
{
    Lock(&reserveLock);
    size_t start = (reserveUsed + alignment - 1) & ~(alignment - 1);
    void *memory = nullptr;
    if (start + bytes <= RESERVE_BYTES) {
        memory = reserve + start;
        reserveUsed = start + bytes;
    }
    Unlock(&reserveLock);
    return memory;
}

bool IsInReserve(const void *memory)
{
    const auto *bytes = static_cast<const unsigned char *>(memory);
    return bytes >= reserve && bytes < reserve + RESERVE_BYTES;
}

// Frees a copy or table: the heap's go back to it, the reserve's stay.
void Release(void *memory)
{
    if (!IsInReserve(memory))
        free(memory);
}

// The calling thread's word: in its TLS block, 4 bytes in (past the block's self-reference), at the word's offset in the
// template.
ThreadTable **TableOfThisThread()
{
    auto *block = static_cast<char *>(KeGetCurrentThread()->TlsData);
    return reinterpret_cast<ThreadTable **>(block + 4 + (&xodk_emulated_tls_table - &_tls_start));
}

VOID WINAPI FreeThreadTable(PVOID)
{
    ThreadTable **table = TableOfThisThread();
    if (*table == nullptr)
        return;
    for (size_t index = 0; index < (*table)->count; index++)
        Release((*table)->copies[index]);
    Release(*table);
    *table = nullptr;
}

uintptr_t IndexOf(__emutls_control *control)
{
    uintptr_t index = __atomic_load_n(&control->object.index, __ATOMIC_ACQUIRE);
    if (index != 0)
        return index;
    Lock(&indexLock);
    index = control->object.index;
    if (index == 0) {
        index = ++lastIndex;
        __atomic_store_n(&control->object.index, index, __ATOMIC_RELEASE);
    }
    Unlock(&indexLock);
    return index;
}

// Makes the fiber-local slot that frees threads' tables, once. Fiber-local storage keeps its own per-thread data in a
// thread-local variable, so this runs with the calling thread's table already in place.
void PrepareExitSlot()
{
    static LONG slotLock;
    Lock(&slotLock);
    bool needed = exitSlot == FLS_OUT_OF_INDEXES;
    Unlock(&slotLock);
    if (!needed)
        return;
    DWORD slot = FlsAlloc(FreeThreadTable);
    Lock(&slotLock);
    if (exitSlot == FLS_OUT_OF_INDEXES)
        exitSlot = slot;
    else if (slot != FLS_OUT_OF_INDEXES)
        FlsFree(slot);
    Unlock(&slotLock);
}

// The calling thread's table, grown to hold index; registers the thread for freeing when it first gets one. The table
// is stored before the registration, which itself uses thread-local variables.
ThreadTable *TableFor(uintptr_t index)
{
    ThreadTable **table = TableOfThisThread();
    if (*table != nullptr && (*table)->count >= index)
        return *table;
    size_t oldCount = *table != nullptr ? (*table)->count : 0;
    size_t newCount = index + 16;
    size_t oldBytes = sizeof(ThreadTable) + oldCount * sizeof(void *);
    size_t newBytes = sizeof(ThreadTable) + newCount * sizeof(void *);
    ThreadTable *grown = nullptr;
    if (!IsInReserve(*table))
        grown = static_cast<ThreadTable *>(realloc(*table, newBytes));
    if (grown == nullptr) {
        // realloc left the old table as it was; the new one comes from the reserve.
        grown = static_cast<ThreadTable *>(TakeFromReserve(newBytes, alignof(ThreadTable)));
        if (grown == nullptr)
            abort();
        if (*table != nullptr) {
            memcpy(grown, *table, oldBytes);
            Release(*table);
        }
    }
    memset(grown->copies + oldCount, 0, (newCount - oldCount) * sizeof(void *));
    grown->count = newCount;
    bool first = *table == nullptr;
    *table = grown;
    if (first) {
        PrepareExitSlot();
        if (exitSlot != FLS_OUT_OF_INDEXES)
            FlsSetValue(exitSlot, reinterpret_cast<PVOID>(1));
    }
    return *table;
}

// A new copy of the variable: its initial value, or zeros.
void *NewCopy(__emutls_control *control)
{
    size_t alignment = control->align > sizeof(void *) ? control->align : sizeof(void *);
    void *copy = memalign(alignment, control->size);
    if (copy == nullptr)
        copy = TakeFromReserve(control->size, alignment);
    if (copy == nullptr)
        abort();
    if (control->value != nullptr)
        memcpy(copy, control->value, control->size);
    else
        memset(copy, 0, control->size);
    return copy;
}

}  // namespace

extern "C" void *__emutls_get_address(__emutls_control *control)
{
    uintptr_t index = IndexOf(control);
    ThreadTable *table = TableFor(index);
    void *&copy = table->copies[index - 1];
    if (copy == nullptr)
        copy = NewCopy(control);
    return copy;
}

// The kernel's first thread has a TLS block that CreateThread did not fill; the start-up code clears its word.
extern "C" void xodk_clear_emulated_tls_table()
{
    if (KeGetCurrentThread()->TlsData != nullptr)
        *TableOfThisThread() = nullptr;
}
