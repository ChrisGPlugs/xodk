// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The wide (W) file functions, for code that passes UTF-16 paths, libc++'s <filesystem> first of all. Each converts its
// paths to UTF-8 and makes them full paths on the current directory (ConvertWidePath, paths.cpp), then calls its A
// function, so both name the same file. The kernel's file systems take 8-bit names and decide which bytes a name may
// hold: a name FATX cannot store fails there (ERROR_INVALID_NAME). Links, reparse points and naming an open file are
// not on the console, and fail with ERROR_NOT_SUPPORTED. FindFirstFileW and FindNextFileW are in find_files.cpp.

#include "runtime/win32/win32.h"

#include <windows.h>

using xodk::runtime::win32::ConvertWidePath;

// --- Files by name

// Reparse points do not exist on the console's file systems, so FILE_FLAG_OPEN_REPARSE_POINT opens the file itself, as
// it does on Windows for a file that is not one.
extern "C" HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD shareMode, LPSECURITY_ATTRIBUTES security, DWORD disposition,
                              DWORD flagsAndAttributes, HANDLE templateFile)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return INVALID_HANDLE_VALUE;
    return CreateFileA(narrow, access, shareMode, security, disposition, flagsAndAttributes & ~FILE_FLAG_OPEN_REPARSE_POINT, templateFile);
}

extern "C" DWORD GetFileAttributesW(LPCWSTR path)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return INVALID_FILE_ATTRIBUTES;
    return GetFileAttributesA(narrow);
}

extern "C" BOOL GetFileAttributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID result)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return GetFileAttributesExA(narrow, level, result);
}

extern "C" BOOL SetFileAttributesW(LPCWSTR path, DWORD attributes)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return SetFileAttributesA(narrow, attributes);
}

extern "C" BOOL DeleteFileW(LPCWSTR path)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return DeleteFileA(narrow);
}

extern "C" BOOL RemoveDirectoryW(LPCWSTR path)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return RemoveDirectoryA(narrow);
}

extern "C" BOOL CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES security)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return CreateDirectoryA(narrow, security);
}

extern "C" BOOL MoveFileW(LPCWSTR existingPath, LPCWSTR newPath)
{
    char narrowExisting[MAX_PATH];
    char narrowNew[MAX_PATH];
    if (!ConvertWidePath(existingPath, narrowExisting) || !ConvertWidePath(newPath, narrowNew))
        return FALSE;
    return MoveFileA(narrowExisting, narrowNew);
}

extern "C" BOOL MoveFileExW(LPCWSTR existingPath, LPCWSTR newPath, DWORD flags)
{
    char narrowExisting[MAX_PATH];
    char narrowNew[MAX_PATH];
    if (!ConvertWidePath(existingPath, narrowExisting) || !ConvertWidePath(newPath, narrowNew))
        return FALSE;
    return MoveFileExA(narrowExisting, narrowNew, flags);
}

extern "C" BOOL CopyFileW(LPCWSTR existingPath, LPCWSTR newPath, BOOL failIfExists)
{
    char narrowExisting[MAX_PATH];
    char narrowNew[MAX_PATH];
    if (!ConvertWidePath(existingPath, narrowExisting) || !ConvertWidePath(newPath, narrowNew))
        return FALSE;
    return CopyFileA(narrowExisting, narrowNew, failIfExists);
}

extern "C" BOOL GetDiskFreeSpaceExW(LPCWSTR path, PULARGE_INTEGER freeBytesForCaller, PULARGE_INTEGER totalBytes, PULARGE_INTEGER freeBytes)
{
    char narrow[MAX_PATH];
    if (!ConvertWidePath(path, narrow))
        return FALSE;
    return GetDiskFreeSpaceExA(narrow, freeBytesForCaller, totalBytes, freeBytes);
}

// --- What the console's file systems do not have

extern "C" BOOLEAN CreateSymbolicLinkW(LPCWSTR, LPCWSTR, DWORD)
{
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

extern "C" BOOL CreateHardLinkW(LPCWSTR, LPCWSTR, LPSECURITY_ATTRIBUTES)
{
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

// The kernel keeps no name for an open file that it gives back on every file system.
extern "C" DWORD GetFinalPathNameByHandleW(HANDLE, LPWSTR, DWORD, DWORD)
{
    SetLastError(ERROR_NOT_SUPPORTED);
    return 0;
}

// No control code reaches a driver: reading a reparse point (FSCTL_GET_REPARSE_POINT), the one libc++ sends, has no
// point on file systems without them.
extern "C" BOOL DeviceIoControl(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD bytesReturned, LPOVERLAPPED)
{
    if (bytesReturned != nullptr)
        *bytesReturned = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
