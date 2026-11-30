// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2020 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Samuel Cuella
// SPDX-FileCopyrightText: 2023 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// Virtual memory (VirtualAlloc, VirtualFree, VirtualQuery) on the kernel's Nt* calls, ZeroMemory, and GetSystemInfo:
// the console's one processor and its 4 KB pages.

#include "runtime/win32/win32.h"

#include <cassert>
#include "runtime/kernel/kernel.h"
#include <windows.h>

using xodk::runtime::win32::SetLastErrorFromStatus;

extern "C" LPVOID VirtualAlloc(LPVOID address, SIZE_T size, DWORD allocationType, DWORD protection)
{
    assert(KeGetCurrentIrql() < DISPATCH_LEVEL);
    NTSTATUS status = NtAllocateVirtualMemory(&address, 0, &size, allocationType, protection);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return nullptr;
    }
    return address;
}

// MEM_RELEASE frees a whole allocation, so it takes a size of 0, as on Windows.
extern "C" BOOL VirtualFree(LPVOID address, SIZE_T size, DWORD freeType)
{
    if ((freeType & MEM_RELEASE) != 0 && size != 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    NTSTATUS status = NtFreeVirtualMemory(&address, &size, freeType);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return FALSE;
    }
    return TRUE;
}

extern "C" SIZE_T VirtualQuery(LPCVOID address, PMEMORY_BASIC_INFORMATION information, SIZE_T)
{
    NTSTATUS status = NtQueryVirtualMemory(const_cast<LPVOID>(address), information);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return 0;
    }
    return sizeof(MEMORY_BASIC_INFORMATION);
}

extern "C" VOID WINAPI ZeroMemory(PVOID destination, SIZE_T length)
{
    RtlZeroMemory(destination, length);
}

extern "C" void GetSystemInfo(LPSYSTEM_INFO information)
{
    assert(information != nullptr);
    information->DUMMYUNIONNAME.DUMMYSTRUCTNAME.wProcessorArchitecture = PROCESSOR_ARCHITECTURE_INTEL;
    information->dwPageSize = PAGE_SIZE;
    information->dwActiveProcessorMask = 1;
    information->dwNumberOfProcessors = 1;
    information->dwAllocationGranularity = PAGE_SIZE;
}
