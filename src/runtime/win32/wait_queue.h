// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The wait queue under XODK's condition variables and libc++'s mutexes: a spin lock and a list of wait blocks, each on
// the waiting thread's stack with a kernel event in it. Titles run in ring 0, so the kernel's event calls are plain
// calls. Waiters are woken in the order they came, each by its own block: a wakeup is never lost to a waiter that has
// not counted itself in yet, and never taken by one that came later.

#pragma once

#include "runtime/kernel/kernel.h"

namespace xodk::runtime::win32 {

// One waiting thread: on its stack while it waits.
struct WaitBlock {
    KEVENT event;
    WaitBlock *next;
    bool woken;
};

// A spin lock (held only for a few instructions, never across a wait) and the waiting threads, first to last. All
// zeros is an empty queue.
struct WaitQueue {
    LONG lock;
    WaitBlock *first;
    WaitBlock *last;
};

void LockQueue(WaitQueue *queue);
void UnlockQueue(WaitQueue *queue);

// Appends block to the queue (the queue's lock held).
void Enqueue(WaitQueue *queue, WaitBlock *block);

// Takes the first waiter off the queue and marks it woken (the queue's lock held); null when there is none.
[[nodiscard]] WaitBlock *Dequeue(WaitQueue *queue);

// Waits for block's event; timeout (the kernel's time: negative relative, positive absolute) is null for no limit.
// Returns whether the event came.
bool WaitFor(WaitBlock *block, PLARGE_INTEGER timeout);

// Wakes the first waiter, if there is one.
void WakeFirst(WaitQueue *queue);

// Wakes every waiter.
void WakeAll(WaitQueue *queue);

// Joins queue, calls release (which lets go of the caller's lock), waits until woken or timeout passes (null: no
// limit), and calls reacquire. Returns whether a wake ended the wait.
bool WaitInQueue(WaitQueue *queue, PLARGE_INTEGER timeout, void (*release)(void *), void (*reacquire)(void *), void *lock);

}  // namespace xodk::runtime::win32
