// SPDX-License-Identifier: MIT

// SPDX-FileCopyrightText: 2019-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2021 Erik Abair

#ifndef __FILEAPI_H__
#define __FILEAPI_H__

#include <winbase.h>
#include <windef.h>
#include <winnt.h>

#ifdef __cplusplus
extern "C" {
#endif

DWORD GetFileAttributesA (LPCSTR lpFileName);
BOOL GetFileAttributesExA (LPCSTR lpFileName, GET_FILEEX_INFO_LEVELS fInfoLevelId, LPVOID lpFileInformation);
BOOL SetFileAttributesA (LPCSTR lpFileName, DWORD dwFileAttributes);

LONG CompareFileTime (const FILETIME *lpFileTime1, const FILETIME *lpFileTime2);
BOOL GetFileTime (HANDLE hFile, LPFILETIME lpCreationTime, LPFILETIME lpLastAccessTime, LPFILETIME lpLastWriteTime);
BOOL SetFileTime (HANDLE hFile, const FILETIME *lpCreationTime, const FILETIME *lpLastAccessTime, const FILETIME *lpLastWriteTime);

#define CREATE_NEW        1
#define CREATE_ALWAYS     2
#define OPEN_EXISTING     3
#define OPEN_ALWAYS       4
#define TRUNCATE_EXISTING 5

HANDLE CreateFileA (LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
BOOL ReadFile (HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED lpOverlapped);
BOOL WriteFile (HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED lpOverlapped);
BOOL SetEndOfFile (HANDLE hFile);
BOOL FlushFileBuffers (HANDLE hFile);
DWORD SetFilePointer (HANDLE hFile, LONG lDistanceToMove, PLONG lpDistanceToMoveHigh, DWORD dwMoveMethod);
BOOL SetFilePointerEx (HANDLE hFile, LARGE_INTEGER liDistanceToMove, PLARGE_INTEGER lpNewFilePointer, DWORD dwMoveMethod);

DWORD GetFileSize (HANDLE hFile, LPDWORD lpFileSizeHigh);
BOOL GetFileSizeEx (HANDLE hFile, PLARGE_INTEGER lpFileSize);

HANDLE FindFirstFileA (LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData);
BOOL FindNextFileA (HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData);
BOOL FindClose (HANDLE hFindFile);

BOOL DeleteFileA (LPCSTR lpFileName);
BOOL RemoveDirectoryA (LPCSTR lpPathName);
BOOL CreateDirectoryA (LPCSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
BOOL MoveFileA (LPCSTR lpExistingFileName, LPCSTR lpNewFileName);
BOOL CopyFileA (LPCSTR lpExistingFileName, LPCSTR lpNewFileName, BOOL bFailIfExists);

BOOL GetDiskFreeSpaceExA (LPCSTR lpDirectoryName, PULARGE_INTEGER lpFreeBytesAvailableToCaller, PULARGE_INTEGER lpTotalNumberOfBytes, PULARGE_INTEGER lpTotalNumberOfFreeBytes);
BOOL GetDiskFreeSpaceA (LPCSTR lpRootPathName, LPDWORD lpSectorsPerCluster, LPDWORD lpBytesPerSector, LPDWORD lpNumberOfFreeClusters, LPDWORD lpTotalNumberOfClusters);
DWORD GetLogicalDrives (VOID);
DWORD GetLogicalDriveStringsA (DWORD nBufferLength, LPSTR lpBuffer);

typedef struct _BY_HANDLE_FILE_INFORMATION
{
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD dwVolumeSerialNumber;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD nNumberOfLinks;
    DWORD nFileIndexHigh;
    DWORD nFileIndexLow;
} BY_HANDLE_FILE_INFORMATION, *PBY_HANDLE_FILE_INFORMATION, *LPBY_HANDLE_FILE_INFORMATION;

BOOL SetFileInformationByHandle (HANDLE hFile, FILE_INFO_BY_HANDLE_CLASS FileInformationClass, LPVOID lpFileInformation, DWORD dwBufferSize);
BOOL GetFileInformationByHandle (HANDLE hFile, LPBY_HANDLE_FILE_INFORMATION lpFileInformation);

// The wide functions (src/runtime/win32/wide_files.cpp; the searches in find_files.cpp): the path is converted to UTF-8, made a full path on the current
// directory, and passed to the A function. A path that is not UTF-16 (an unpaired surrogate) fails with
// ERROR_INVALID_NAME, one longer than MAX_PATH bytes with ERROR_FILENAME_EXCED_RANGE.
HANDLE CreateFileW (LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
                    DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
DWORD GetFileAttributesW (LPCWSTR lpFileName);
BOOL GetFileAttributesExW (LPCWSTR lpFileName, GET_FILEEX_INFO_LEVELS fInfoLevelId, LPVOID lpFileInformation);
BOOL SetFileAttributesW (LPCWSTR lpFileName, DWORD dwFileAttributes);
HANDLE FindFirstFileW (LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindFileData);
BOOL FindNextFileW (HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindFileData);
BOOL DeleteFileW (LPCWSTR lpFileName);
BOOL RemoveDirectoryW (LPCWSTR lpPathName);
BOOL CreateDirectoryW (LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
BOOL MoveFileW (LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName);
BOOL GetDiskFreeSpaceExW (LPCWSTR lpDirectoryName, PULARGE_INTEGER lpFreeBytesAvailableToCaller, PULARGE_INTEGER lpTotalNumberOfBytes,
                          PULARGE_INTEGER lpTotalNumberOfFreeBytes);

// The kernel cannot name an open file: GetFinalPathNameByHandleW fails with ERROR_NOT_SUPPORTED.
#define FILE_NAME_NORMALIZED 0x0
#define FILE_NAME_OPENED     0x8
#define VOLUME_NAME_DOS      0x0
DWORD GetFinalPathNameByHandleW (HANDLE hFile, LPWSTR lpszFilePath, DWORD cchFilePath, DWORD dwFlags);

// Full paths and the temporary folder (src/runtime/win32/paths.cpp).
DWORD GetFullPathNameA (LPCSTR lpFileName, DWORD nBufferLength, LPSTR lpBuffer, LPSTR *lpFilePart);
DWORD GetFullPathNameW (LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, LPWSTR *lpFilePart);
DWORD GetTempPathA (DWORD nBufferLength, LPSTR lpBuffer);
DWORD GetTempPathW (DWORD nBufferLength, LPWSTR lpBuffer);

// The A functions' file names are UTF-8, CP_ACP (src/runtime/win32/text_conversion.cpp): TRUE.
BOOL AreFileApisANSI (VOID);

#ifndef UNICODE
#define GetFileAttributes      GetFileAttributesA
#define GetFileAttributesEx    GetFileAttributesExA
#define SetFileAttributes      SetFileAttributesA
#define CreateFile             CreateFileA
#define FindFirstFile          FindFirstFileA
#define FindNextFile           FindNextFileA
#define DeleteFile(...)        DeleteFileA(__VA_ARGS__)
#define RemoveDirectory(...)   RemoveDirectoryA(__VA_ARGS__)
#define CreateDirectory(...)   CreateDirectoryA(__VA_ARGS__)
#define MoveFile(...)          MoveFileA(__VA_ARGS__)
#define CopyFile(...)          CopyFileA(__VA_ARGS__)
#define GetDiskFreeSpaceEx     GetDiskFreeSpaceExA
#define GetDiskFreeSpace       GetDiskFreeSpaceA
#define GetLogicalDriveStrings GetLogicalDriveStringsA
#define GetFullPathName        GetFullPathNameA
#define GetTempPath            GetTempPathA
#else
#error XODK does not support the Unicode (W) Win32 API; use the A functions
#endif

#ifdef __cplusplus
}
#endif

#endif
