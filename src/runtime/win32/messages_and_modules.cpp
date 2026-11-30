// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Jannik Vogel
// SPDX-FileCopyrightText: 2021 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// Win32 functions ports and libc++/libunwind call that have little to do on the console: error messages without a
// message table, LocalAlloc/LocalFree on the C heap, the process pseudo-handle, a console that is not there, shell
// folders that do not exist, and modules: the title is one image, whose own exports (its .edataxb section) GetProcAddress
// finds, and no library can be loaded; "kernel32.dll" stands for this Win32 layer, for code that looks its lock
// functions up at run time.

#include <psapi.h>
#include <shlobj_core.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// --- Local memory

extern "C" HLOCAL LocalAlloc(UINT flags, SIZE_T size)
{
    void *block = (flags & LMEM_ZEROINIT) != 0 ? calloc(1, size) : malloc(size);
    if (block == nullptr)
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return block;
}

extern "C" HLOCAL LocalFree(HLOCAL block)
{
    free(block);
    return nullptr;
}

// --- Messages

// Only FORMAT_MESSAGE_FROM_SYSTEM is supported, and its text is "Error N.". Returns the length without the terminator.
extern "C" DWORD FormatMessageA(DWORD flags, LPCVOID, DWORD messageId, DWORD, LPSTR buffer, DWORD size, va_list *)
{
    if ((flags & FORMAT_MESSAGE_FROM_SYSTEM) == 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    char text[32];
    int length = snprintf(text, sizeof(text), "Error %lu.", messageId);
    if ((flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) != 0) {
        auto *allocated = static_cast<char *>(LocalAlloc(LMEM_FIXED, length + 1));
        if (allocated == nullptr)
            return 0;
        memcpy(allocated, text, length + 1);
        *reinterpret_cast<char **>(buffer) = allocated;
        return length;
    }
    if (size <= static_cast<DWORD>(length)) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    memcpy(buffer, text, length + 1);
    return length;
}

// --- Process and console

// The pseudo-handle of the title's own process, as Windows returns it.
extern "C" HANDLE GetCurrentProcess(void)
{
    return reinterpret_cast<HANDLE>(-1);
}

// There is no console window: its mode cannot be read and nothing can be written to it.
extern "C" BOOL GetConsoleMode(HANDLE, LPDWORD)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

extern "C" BOOL WriteConsoleW(HANDLE, const void *, DWORD, LPDWORD, LPVOID)
{
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

// --- Modules

// The title is one image without loadable modules.
extern "C" BOOL EnumProcessModules(HANDLE, HMODULE *, DWORD, LPDWORD needed)
{
    if (needed != nullptr)
        *needed = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

extern "C" HMODULE LoadLibraryExA(LPCSTR, HANDLE, DWORD)
{
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
}

extern "C" HMODULE LoadLibraryA(LPCSTR name)
{
    return LoadLibraryExA(name, nullptr, 0);
}

extern "C" BOOL FreeLibrary(HMODULE)
{
    return TRUE;
}

namespace {

// The export directory of the title's image (its .edataxb section), or null when it exports nothing.
const IMAGE_EXPORT_DIRECTORY *FindImageExports()
{
    const XBE_FILE_HEADER *header = CURRENT_XBE_HEADER;
    for (DWORD index = 0; index < header->NumberOfSections; index++) {
        const XBE_SECTION_HEADER &section = header->PointerToSectionTable[index];
        if (memcmp(section.SectionName, ".edataxb", 8) == 0)
            return reinterpret_cast<const IMAGE_EXPORT_DIRECTORY *>(section.VirtualAddress);
    }
    return nullptr;
}

// An address in the export directory, which holds them relative to the image base.
template <typename Type>
Type *AtImageOffset(DWORD offset)
{
    return reinterpret_cast<Type *>(offset + XBE_DEFAULT_BASE);
}

}  // namespace

// --- kernel32.dll: this Win32 layer, for code that looks functions up at run time

namespace {

// The handle GetModuleHandleA gives for kernel32.dll: the address of this, never dereferenced.
const char KERNEL32_MODULE = 0;

// SDL's Windows thread code looks up the slim reader/writer locks and condition variables in kernel32.dll; without
// them it builds its read/write locks and condition variables on kernel semaphores, several kernel calls for every
// lock and unlock (thousands a second in any SDL title). Callers take these through WINAPI (stdcall) function
// pointers, and this layer's functions are cdecl, so each entry is a stdcall wrapper.
VOID WINAPI InitializeSrwLockEntry(PSRWLOCK lock)
{
    InitializeSRWLock(lock);
}

VOID WINAPI AcquireExclusiveEntry(PSRWLOCK lock)
{
    AcquireSRWLockExclusive(lock);
}

BOOLEAN WINAPI TryAcquireExclusiveEntry(PSRWLOCK lock)
{
    return TryAcquireSRWLockExclusive(lock);
}

VOID WINAPI ReleaseExclusiveEntry(PSRWLOCK lock)
{
    ReleaseSRWLockExclusive(lock);
}

VOID WINAPI AcquireSharedEntry(PSRWLOCK lock)
{
    AcquireSRWLockShared(lock);
}

BOOLEAN WINAPI TryAcquireSharedEntry(PSRWLOCK lock)
{
    return TryAcquireSRWLockShared(lock);
}

VOID WINAPI ReleaseSharedEntry(PSRWLOCK lock)
{
    ReleaseSRWLockShared(lock);
}

VOID WINAPI InitializeConditionEntry(PCONDITION_VARIABLE condition)
{
    InitializeConditionVariable(condition);
}

BOOL WINAPI SleepConditionCsEntry(PCONDITION_VARIABLE condition, PCRITICAL_SECTION section, DWORD milliseconds)
{
    return SleepConditionVariableCS(condition, section, milliseconds);
}

BOOL WINAPI SleepConditionSrwEntry(PCONDITION_VARIABLE condition, PSRWLOCK lock, DWORD milliseconds, ULONG flags)
{
    return SleepConditionVariableSRW(condition, lock, milliseconds, flags);
}

VOID WINAPI WakeConditionEntry(PCONDITION_VARIABLE condition)
{
    WakeConditionVariable(condition);
}

VOID WINAPI WakeAllConditionEntry(PCONDITION_VARIABLE condition)
{
    WakeAllConditionVariable(condition);
}

struct ModuleExport {
    const char *name;
    FARPROC address;
};

const ModuleExport KERNEL32_EXPORTS[] = {
    {"InitializeSRWLock", reinterpret_cast<FARPROC>(InitializeSrwLockEntry)},
    {"AcquireSRWLockExclusive", reinterpret_cast<FARPROC>(AcquireExclusiveEntry)},
    {"TryAcquireSRWLockExclusive", reinterpret_cast<FARPROC>(TryAcquireExclusiveEntry)},
    {"ReleaseSRWLockExclusive", reinterpret_cast<FARPROC>(ReleaseExclusiveEntry)},
    {"AcquireSRWLockShared", reinterpret_cast<FARPROC>(AcquireSharedEntry)},
    {"TryAcquireSRWLockShared", reinterpret_cast<FARPROC>(TryAcquireSharedEntry)},
    {"ReleaseSRWLockShared", reinterpret_cast<FARPROC>(ReleaseSharedEntry)},
    {"InitializeConditionVariable", reinterpret_cast<FARPROC>(InitializeConditionEntry)},
    {"SleepConditionVariableCS", reinterpret_cast<FARPROC>(SleepConditionCsEntry)},
    {"SleepConditionVariableSRW", reinterpret_cast<FARPROC>(SleepConditionSrwEntry)},
    {"WakeConditionVariable", reinterpret_cast<FARPROC>(WakeConditionEntry)},
    {"WakeAllConditionVariable", reinterpret_cast<FARPROC>(WakeAllConditionEntry)},
};

HMODULE Kernel32Module()
{
    return reinterpret_cast<HMODULE>(const_cast<char *>(&KERNEL32_MODULE));
}

bool SameNameIgnoringCase(const char *left, const char *right)
{
    for (; *left != 0 && *right != 0; left++, right++) {
        char a = *left >= 'A' && *left <= 'Z' ? static_cast<char>(*left - 'A' + 'a') : *left;
        char b = *right >= 'A' && *right <= 'Z' ? static_cast<char>(*right - 'A' + 'a') : *right;
        if (a != b)
            return false;
    }
    return *left == *right;
}

}  // namespace

// kernel32.dll is this layer; the title itself (no name) and every other module are not there.
extern "C" HMODULE GetModuleHandleA(LPCSTR name)
{
    if (name != nullptr && SameNameIgnoringCase(name, "kernel32.dll"))
        return Kernel32Module();
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
}

// With no module, name is looked up in the title's own exports: its index in the name table indexes the ordinal table,
// whose entry indexes the address table.
extern "C" FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
    if (module == Kernel32Module()) {
        for (const ModuleExport &entry : KERNEL32_EXPORTS) {
            if (strcmp(name, entry.name) == 0)
                return entry.address;
        }
        SetLastError(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }
    if (module != nullptr) {
        SetLastError(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }
    const IMAGE_EXPORT_DIRECTORY *exports = FindImageExports();
    if (exports == nullptr) {
        SetLastError(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }
    auto *names = AtImageOffset<const DWORD>(exports->AddressOfNames);
    auto *ordinals = AtImageOffset<const WORD>(exports->AddressOfNameOrdinals);
    auto *functions = AtImageOffset<const DWORD>(exports->AddressOfFunctions);
    for (DWORD index = 0; index < exports->NumberOfNames; index++) {
        if (strcmp(name, AtImageOffset<const char>(names[index])) == 0)
            return reinterpret_cast<FARPROC>(functions[ordinals[index]] + XBE_DEFAULT_BASE);
    }
    SetLastError(ERROR_PROC_NOT_FOUND);
    return nullptr;
}

// --- Shell folders

// The console has no special folders (documents, application data); titles keep their data on their own drives.
extern "C" BOOL SHGetSpecialFolderPathA(HWND, LPSTR, int, BOOL)
{
    return FALSE;
}
