// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// picolibc's locks (its sys/lock.h "retargetable locking"): the functions it locks with, on the kernel's critical
// sections; the static locks it names are in static_locks.c. Every lock is recursive; a lock picolibc declares statically is set up on its
// first use. picolibc's own placeholder versions (libc/misc/lock.c) are left out of its build (make/picolibc).

#include "runtime/c/locks.h"

#include <stdlib.h>
#include <sys/lock.h>

// --- The lock

namespace {

constexpr LONG LOCK_UNINITIALIZED = 0;
constexpr LONG LOCK_INITIALIZING = 1;
constexpr LONG LOCK_READY = 2;

// Sets the lock up the first time any thread uses it; a thread that loses the race waits until the winner is done.
void PrepareLock(__lock *lock)
{
    if (__atomic_load_n(&lock->state, __ATOMIC_ACQUIRE) == LOCK_READY)
        return;
    LONG expected = LOCK_UNINITIALIZED;
    if (__atomic_compare_exchange_n(&lock->state, &expected, LOCK_INITIALIZING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        RtlInitializeCriticalSection(&lock->section);
        __atomic_store_n(&lock->state, LOCK_READY, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&lock->state, __ATOMIC_ACQUIRE) != LOCK_READY) {
        // Another thread is setting the lock up; give it the processor.
        NtYieldExecution();
    }
}

}  // namespace

// --- picolibc's lock functions

extern "C" void __retarget_lock_init(_LOCK_T *lock)
{
    auto *created = static_cast<__lock *>(calloc(1, sizeof(__lock)));
    if (created == nullptr)
        abort();
    PrepareLock(created);
    *lock = created;
}

extern "C" void __retarget_lock_init_recursive(_LOCK_T *lock)
{
    __retarget_lock_init(lock);
}

extern "C" void __retarget_lock_close(_LOCK_T lock)
{
    free(lock);
}

extern "C" void __retarget_lock_close_recursive(_LOCK_T lock)
{
    __retarget_lock_close(lock);
}

extern "C" void __retarget_lock_acquire(_LOCK_T lock)
{
    PrepareLock(lock);
    RtlEnterCriticalSection(&lock->section);
}

extern "C" void __retarget_lock_acquire_recursive(_LOCK_T lock)
{
    __retarget_lock_acquire(lock);
}

extern "C" void __retarget_lock_release(_LOCK_T lock)
{
    RtlLeaveCriticalSection(&lock->section);
}

extern "C" void __retarget_lock_release_recursive(_LOCK_T lock)
{
    __retarget_lock_release(lock);
}
