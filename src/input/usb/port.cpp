// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Ryan Wendland
// SPDX-FileCopyrightText: 2021 Lucas Eriksson
// SPDX-FileCopyrightText: 2021-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The Xbox port of the USB host library: the functions libusbohci (usbh_lib.h) leaves to the platform, under its names.
// The controller's interrupt is IRQ 1; its service routine masks the controller and queues a DPC that runs the
// library's handler. The controller's DMA memory comes from contiguous, uncached memory below 64 MB.

#include "input/usb/usb_host.h"
#include <xodk/debug/screen.hpp>
#include "runtime/kernel/kernel.h"
#include <windows.h>

extern "C" void OHCI_IRQHandler(void);

namespace {

constexpr uintptr_t CONTIGUOUS_MAPPING = 0x80000000;
constexpr ULONG DMA_MEMORY_LIMIT = 64 * 1024 * 1024;

KINTERRUPT interrupt;
KDPC dpc;

BOOLEAN __stdcall ServiceInterrupt(PKINTERRUPT, PVOID)
{
    DISABLE_OHCI_IRQ();
    KeInsertQueueDpc(&dpc, nullptr, nullptr);
    return TRUE;
}

VOID NTAPI RunInterruptHandler(PKDPC, PVOID, PVOID, PVOID)
{
    OHCI_IRQHandler();
    ENABLE_OHCI_IRQ();
}

}  // namespace

extern "C" void usbh_ohci_irq_init(void)
{
    KIRQL irql;
    ULONG vector = HalGetInterruptVector(USB_IRQ, &irql);
    KeInitializeInterrupt(&interrupt, ServiceInterrupt, nullptr, vector, irql, LevelSensitive, FALSE);
    KeInitializeDpc(&dpc, RunInterruptHandler, nullptr);
    KeConnectInterrupt(&interrupt);
}

extern "C" void usbh_ohci_irq_deinit(void)
{
    KeDisconnectInterrupt(&interrupt);
    KeRemoveQueueDpc(&dpc);
}

extern "C" void *usbh_allocate_memory_pool(uint32_t size, uint32_t boundary)
{
    return MmAllocateContiguousMemoryEx(size, 0, DMA_MEMORY_LIMIT, boundary, PAGE_READWRITE | PAGE_NOCACHE);
}

extern "C" void usbh_free_memory_pool(void *pool)
{
    MmFreeContiguousMemory(pool);
}

// The library counts time in 10 ms ticks.
extern "C" uint32_t usbh_get_ticks(void)
{
    return GetTickCount() / 10;
}

extern "C" void usbh_delay_us(int microseconds)
{
    LARGE_INTEGER duration;
    duration.QuadPart = static_cast<LONGLONG>(microseconds) * -10;
    while (KeDelayExecutionThread(UserMode, FALSE, &duration) == STATUS_ALERTED) {
        // An alert ends the wait early; it is waited again.
    }
}

// The controller's physical addresses and the processor's view of them: contiguous memory is mapped at 0x80000000 on.
extern "C" void *usbh_dma_to_virt(void *physicalAddress)
{
    auto address = reinterpret_cast<uintptr_t>(physicalAddress);
    if (address == 0 || (address & CONTIGUOUS_MAPPING) != 0)
        return physicalAddress;
    return reinterpret_cast<void *>(address | CONTIGUOUS_MAPPING);
}

extern "C" void *usbh_virt_to_dma(void *virtualAddress)
{
    auto address = reinterpret_cast<uintptr_t>(virtualAddress);
    if (address == CONTIGUOUS_MAPPING)
        return nullptr;
    if ((address & CONTIGUOUS_MAPPING) == 0)
        return virtualAddress;
    return reinterpret_cast<void *>(MmGetPhysicalAddress(virtualAddress));
}

extern "C" void usbh_sysprintf(const char *text)
{
    xodk::debug::screen::Print("%s", text);
}
