// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Jannik Vogel
// SPDX-FileCopyrightText: 2021 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// Win32 functions ports and libc++/libunwind call that have little to do on the console: error messages without a
// message table, LocalAlloc/LocalFree on the C heap, the process pseudo-handle, a console that is not there, shell
// folders that do not exist, and modules: the title is one image, whose own exports (its .edataxb section) GetProcAddress
// finds, and no library can be loaded.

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

// With no module, name is looked up in the title's own exports: its index in the name table indexes the ordinal table,
// whose entry indexes the address table.
extern "C" FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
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
