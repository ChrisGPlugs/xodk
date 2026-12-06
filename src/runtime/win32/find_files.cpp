// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2020 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// Listing a folder (FindFirstFileA/W, FindNextFileA/W, FindClose): the folder is opened as a directory handle, which is
// the search handle, and the kernel returns one entry matching the mask per query. The wide calls convert the path to
// UTF-8 (paths.cpp) and the names found back to UTF-16, U+FFFD standing for bytes that are not UTF-8.

#include "runtime/win32/win32.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include "runtime/kernel/kernel.h"
#include <windows.h>

using xodk::runtime::win32::ConvertWidePath;
using xodk::runtime::win32::SetLastErrorFromStatus;

namespace {

// One directory entry with room for the longest name (the structure holds its first character).
struct DirectoryEntry {
    FILE_DIRECTORY_INFORMATION information;
    char nameRest[MAX_PATH - 2];
};

void FillFindData(const FILE_DIRECTORY_INFORMATION &entry, LPWIN32_FIND_DATAA findData)
{
    findData->dwFileAttributes = entry.FileAttributes;
    findData->ftCreationTime.dwLowDateTime = entry.CreationTime.LowPart;
    findData->ftCreationTime.dwHighDateTime = entry.CreationTime.HighPart;
    findData->ftLastAccessTime.dwLowDateTime = entry.LastAccessTime.LowPart;
    findData->ftLastAccessTime.dwHighDateTime = entry.LastAccessTime.HighPart;
    findData->ftLastWriteTime.dwLowDateTime = entry.LastWriteTime.LowPart;
    findData->ftLastWriteTime.dwHighDateTime = entry.LastWriteTime.HighPart;
    findData->nFileSizeHigh = entry.EndOfFile.HighPart;
    findData->nFileSizeLow = entry.EndOfFile.LowPart;
    memcpy(findData->cFileName, entry.FileName, entry.FileNameLength);
    findData->cFileName[entry.FileNameLength] = '\0';
    findData->cAlternateFileName[0] = '\0';
}

// Reads the next entry of folder into findData (with mask on the first query, which restarts the listing).
NTSTATUS QueryNextEntry(HANDLE folder, PANSI_STRING mask, LPWIN32_FIND_DATAA findData)
{
    DirectoryEntry entry;
    memset(&entry, 0, sizeof(entry));
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtQueryDirectoryFile(folder, nullptr, nullptr, nullptr, &ioStatus, &entry, sizeof(entry), FileDirectoryInformation, mask,
                                           mask != nullptr ? TRUE : FALSE);
    if (NT_SUCCESS(status))
        FillFindData(entry.information, findData);
    return status;
}

// What a search does when the mask matches nothing in the folder.
enum class WhenNothingMatches : uint8_t {
    FAIL,       // fail with ERROR_FILE_NOT_FOUND, as Windows does
    FIND_DOT,   // find "." when the mask matches every name, as Windows does in any folder but a drive's root
};

// FindFirstFileA, and FindFirstFileW once the path is converted. The console's file systems list neither "." nor "..",
// so an empty folder's search finds nothing; with WhenNothingMatches::FIND_DOT it finds "." there instead, so that a
// caller that lists "folder\*" can tell an empty folder from a missing one as on Windows (libc++'s directory_iterator
// does).
HANDLE StartSearch(LPCSTR path, LPWIN32_FIND_DATAA findData, WhenNothingMatches whenNothingMatches)
{
    if (strlen(path) >= MAX_PATH) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return INVALID_HANDLE_VALUE;
    }
    ANSI_STRING folder;
    RtlInitAnsiString(&folder, path);
    USHORT maskOffset = folder.Length;
    while (maskOffset > 0 && folder.Buffer[maskOffset - 1] != '\\')
        maskOffset--;
    ANSI_STRING mask;
    mask.Buffer = folder.Buffer + maskOffset;
    mask.Length = folder.Length - maskOffset;
    mask.MaximumLength = mask.Length;
    folder.Length = maskOffset;
    folder.MaximumLength = folder.Length;
    if (folder.Length == 0 || mask.Length == 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    // An empty mask matches every entry, where the kernel's "*.*" would skip names without a dot.
    if (mask.Length == 3 && memcmp(mask.Buffer, "*.*", 3) == 0)
        mask.Length = 0;
    bool matchesEveryName = mask.Length == 0 || (mask.Length == 1 && mask.Buffer[0] == '*');

    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &folder, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    HANDLE handle;
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtOpenFile(&handle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes, &ioStatus, FILE_SHARE_READ,
                                 FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return INVALID_HANDLE_VALUE;
    }
    status = QueryNextEntry(handle, &mask, findData);
    bool nothingMatched = status == STATUS_NO_SUCH_FILE || status == STATUS_NO_MORE_FILES;
    if (nothingMatched && matchesEveryName && whenNothingMatches == WhenNothingMatches::FIND_DOT) {
        memset(findData, 0, sizeof(*findData));
        findData->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        findData->cFileName[0] = '.';
        return handle;
    }
    if (!NT_SUCCESS(status)) {
        NtClose(handle);
        if (nothingMatched)
            SetLastError(ERROR_FILE_NOT_FOUND);
        else
            SetLastErrorFromStatus(status);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

// Copies found into findData with the names in UTF-16.
void ConvertFindData(const WIN32_FIND_DATAA &found, LPWIN32_FIND_DATAW findData)
{
    findData->dwFileAttributes = found.dwFileAttributes;
    findData->ftCreationTime = found.ftCreationTime;
    findData->ftLastAccessTime = found.ftLastAccessTime;
    findData->ftLastWriteTime = found.ftLastWriteTime;
    findData->nFileSizeHigh = found.nFileSizeHigh;
    findData->nFileSizeLow = found.nFileSizeLow;
    findData->dwReserved0 = 0;
    findData->dwReserved1 = 0;
    // A name of fewer than MAX_PATH bytes has fewer than MAX_PATH UTF-16 units.
    if (MultiByteToWideChar(CP_UTF8, 0, found.cFileName, -1, findData->cFileName, MAX_PATH) == 0)
        findData->cFileName[0] = L'\0';
    findData->cAlternateFileName[0] = L'\0';
}

}  // namespace

// path is a folder and a mask after its last '\' ("D:\media\*.wav"); "*.*" lists every entry, as on Windows.
extern "C" HANDLE FindFirstFileA(LPCSTR path, LPWIN32_FIND_DATAA findData)
{
    return StartSearch(path, findData, WhenNothingMatches::FAIL);
}

// The path is relative to the current directory. A folder with nothing in it finds "." for "folder\*" (StartSearch).
extern "C" HANDLE FindFirstFileW(LPCWSTR path, LPWIN32_FIND_DATAW findData)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAA found;
    HANDLE search = StartSearch(narrow, &found, WhenNothingMatches::FIND_DOT);
    if (search != INVALID_HANDLE_VALUE)
        ConvertFindData(found, findData);
    return search;
}

extern "C" BOOL FindNextFileA(HANDLE search, LPWIN32_FIND_DATAA findData)
{
    NTSTATUS status = QueryNextEntry(search, nullptr, findData);
    if (status == STATUS_NO_MORE_FILES) {
        SetLastError(ERROR_NO_MORE_FILES);
        return FALSE;
    }
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return FALSE;
    }
    return TRUE;
}

extern "C" BOOL FindNextFileW(HANDLE search, LPWIN32_FIND_DATAW findData)
{
    WIN32_FIND_DATAA found;
    if (!FindNextFileA(search, &found))
        return FALSE;
    ConvertFindData(found, findData);
    return TRUE;
}

extern "C" BOOL FindClose(HANDLE search)
{
    NTSTATUS status = NtClose(search);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return FALSE;
    }
    return TRUE;
}
