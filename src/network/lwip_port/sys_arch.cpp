// SPDX-License-Identifier: BSD-3-Clause
// SPDX-FileCopyrightText: 2001-2003 Swedish Institute of Computer Science
// SPDX-FileCopyrightText: 2015 Matt Borgerson
// SPDX-FileCopyrightText: 2026 XODK contributors

// lwIP's operating system layer on the kernel (lwIP's sys_arch.h contract): the millisecond clock, threads, counting
// semaphores (kernel semaphores), mailboxes (a ring of messages between two semaphores, its indices guarded by raising
// to DPC level so that DPCs may post), the critical section (DPC level), and lwIP's heap (the kernel's pool).

#include <cassert>
#include <cstring>
#include <lwip/opt.h>
#include <lwip/stats.h>
#include <lwip/sys.h>
#include "runtime/kernel/kernel.h"
#include <windows.h>
#include <xodk/profile/profile.hpp>

#if LWIP_DEBUG
extern "C" {
unsigned char debug_flags;
}
#endif

namespace {

// sys_sem_t (arch/sys_arch.h) is laid out as this, without the kernel's headers.
struct Semaphore {
    KSEMAPHORE semaphore;
    int valid;
};

static_assert(sizeof(sys_sem_t) == sizeof(Semaphore));

// A semaphore counts up to this.
constexpr LONG SEMAPHORE_LIMIT = 10000;

// The kernel pool tag of lwIP's heap ('lwIP').
constexpr ULONG HEAP_TAG = 'PIwl';

Semaphore *SemaphoreOf(sys_sem_t *semaphore)
{
    return reinterpret_cast<Semaphore *>(semaphore);
}

// Takes semaphore if it is free now; whether it did.
bool TryTake(sys_sem_t *semaphore)
{
    LWIP_ASSERT("invalid sem", semaphore != nullptr);
    LARGE_INTEGER noWait;
    noWait.QuadPart = 0;
    NTSTATUS status = KeWaitForSingleObject(&SemaphoreOf(semaphore)->semaphore, Executive, KernelMode, FALSE, &noWait);
    return NT_SUCCESS(status) && status != STATUS_TIMEOUT;
}

void Put(sys_mbox_t *mailbox, void *message)
{
    KIRQL previous = KeRaiseIrqlToDpcLevel();
    mailbox->msgs[mailbox->last % SYS_MBOX_SIZE] = message;
    mailbox->last = mailbox->last + 1;
    KfLowerIrql(previous);
    sys_sem_signal(&mailbox->read_sem);
}

void Take(sys_mbox_t *mailbox, void **message)
{
    KIRQL previous = KeRaiseIrqlToDpcLevel();
    if (message != nullptr)
        *message = mailbox->msgs[mailbox->first % SYS_MBOX_SIZE];
    mailbox->first = mailbox->first + 1;
    KfLowerIrql(previous);
    sys_sem_signal(&mailbox->write_sem);
}

// A thread lwIP starts: its name (lwIP's "tcpip"), function and argument, freed when the thread starts.
struct ThreadStart {
    lwip_thread_fn function;
    void *argument;
    char name[28];
};

DWORD WINAPI RunThread(LPVOID parameter)
{
    auto *start = static_cast<ThreadStart *>(parameter);
    ThreadStart copy = *start;
    delete start;
    if (copy.name[0] != '\0')
        xodk::profile::NameThread(copy.name);
    copy.function(copy.argument);
    return 0;
}

}  // namespace

extern "C" u32_t sys_now(void)
{
    return KeTickCount;
}

extern "C" void sys_init(void)
{
    // Nothing to set up.
}

extern "C" sys_thread_t sys_thread_new(const char *name, lwip_thread_fn function, void *argument, int stackSize, int)
{
    auto *start = new ThreadStart{function, argument, {}};
    if (name != nullptr)
        std::strncpy(start->name, name, sizeof(start->name) - 1);
    HANDLE thread = CreateThread(nullptr, static_cast<SIZE_T>(stackSize), RunThread, start, 0, nullptr);
    if (thread == nullptr)
        delete start;
    return thread;
}

// --- Semaphores

extern "C" err_t sys_sem_new(sys_sem_t *semaphore, u8_t count)
{
    SYS_STATS_INC_USED(sem);
    KeInitializeSemaphore(&SemaphoreOf(semaphore)->semaphore, count, SEMAPHORE_LIMIT);
    SemaphoreOf(semaphore)->valid = 1;
    return ERR_OK;
}

// Waits up to timeout ms (0: no limit); returns the ms waited, or SYS_ARCH_TIMEOUT.
extern "C" u32_t sys_arch_sem_wait(sys_sem_t *semaphore, u32_t timeout)
{
    LWIP_ASSERT("invalid sem", semaphore != nullptr);
    assert(KeGetCurrentIrql() < DISPATCH_LEVEL);
    LARGE_INTEGER limit;
    limit.QuadPart = static_cast<LONGLONG>(timeout) * -10000;
    u32_t started = sys_now();
    NTSTATUS status = KeWaitForSingleObject(&SemaphoreOf(semaphore)->semaphore, Executive, KernelMode, FALSE, timeout != 0 ? &limit : nullptr);
    if (status == STATUS_TIMEOUT)
        return SYS_ARCH_TIMEOUT;
    assert(status == STATUS_SUCCESS);
    return sys_now() - started;
}

extern "C" void sys_sem_signal(sys_sem_t *semaphore)
{
    LWIP_ASSERT("invalid sem", semaphore != nullptr);
    KeReleaseSemaphore(&SemaphoreOf(semaphore)->semaphore, IO_NETWORK_INCREMENT, 1, FALSE);
}

extern "C" void sys_sem_free(sys_sem_t *semaphore)
{
    if (semaphore != nullptr)
        SYS_STATS_DEC(sem.used);
}

extern "C" int sys_sem_valid(sys_sem_t *semaphore)
{
    return semaphore != nullptr ? SemaphoreOf(semaphore)->valid : 0;
}

extern "C" void sys_sem_set_invalid(sys_sem_t *semaphore)
{
    if (semaphore != nullptr)
        SemaphoreOf(semaphore)->valid = 0;
}

// --- Mailboxes

extern "C" err_t sys_mbox_new(sys_mbox_t *mailbox, int)
{
    mailbox->first = 0;
    mailbox->last = 0;
    sys_sem_new(&mailbox->read_sem, 0);
    sys_sem_new(&mailbox->write_sem, SYS_MBOX_SIZE);
    mailbox->valid = 1;
    SYS_STATS_INC_USED(mbox);
    return ERR_OK;
}

extern "C" void sys_mbox_free(sys_mbox_t *mailbox)
{
    if (mailbox == nullptr)
        return;
    SYS_STATS_DEC(mbox.used);
    sys_sem_free(&mailbox->read_sem);
    sys_sem_free(&mailbox->write_sem);
}

extern "C" err_t sys_mbox_trypost(sys_mbox_t *mailbox, void *message)
{
    LWIP_ASSERT("invalid mbox", mailbox != nullptr);
    if (!TryTake(&mailbox->write_sem))
        return ERR_MEM;
    Put(mailbox, message);
    return ERR_OK;
}

extern "C" err_t sys_mbox_trypost_fromisr(sys_mbox_t *mailbox, void *message)
{
    return sys_mbox_trypost(mailbox, message);
}

extern "C" void sys_mbox_post(sys_mbox_t *mailbox, void *message)
{
    LWIP_ASSERT("invalid mbox", mailbox != nullptr);
    sys_arch_sem_wait(&mailbox->write_sem, 0);
    Put(mailbox, message);
}

extern "C" u32_t sys_arch_mbox_tryfetch(sys_mbox_t *mailbox, void **message)
{
    LWIP_ASSERT("invalid mbox", mailbox != nullptr);
    if (!TryTake(&mailbox->read_sem))
        return SYS_MBOX_EMPTY;
    Take(mailbox, message);
    return 0;
}

extern "C" u32_t sys_arch_mbox_fetch(sys_mbox_t *mailbox, void **message, u32_t timeout)
{
    LWIP_ASSERT("invalid mbox", mailbox != nullptr);
    u32_t waited = sys_arch_sem_wait(&mailbox->read_sem, timeout);
    if (waited == SYS_ARCH_TIMEOUT)
        return SYS_ARCH_TIMEOUT;
    Take(mailbox, message);
    return waited;
}

extern "C" int sys_mbox_valid(sys_mbox_t *mailbox)
{
    return mailbox != nullptr ? mailbox->valid : 0;
}

extern "C" void sys_mbox_set_invalid(sys_mbox_t *mailbox)
{
    if (mailbox != nullptr)
        mailbox->valid = 0;
}

// --- Critical sections and the heap

extern "C" sys_prot_t sys_arch_protect(void)
{
    return KeRaiseIrqlToDpcLevel();
}

extern "C" void sys_arch_unprotect(sys_prot_t level)
{
    KfLowerIrql(level);
}

extern "C" void *xodk_lwip_malloc(size_t size)
{
    return ExAllocatePoolWithTag(size, HEAP_TAG);
}

extern "C" void *xodk_lwip_calloc(size_t count, size_t size)
{
    void *memory = xodk_lwip_malloc(count * size);
    if (memory != nullptr)
        RtlZeroMemory(memory, count * size);
    return memory;
}

extern "C" void xodk_lwip_free(void *memory)
{
    ExFreePool(memory);
}
