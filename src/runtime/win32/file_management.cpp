// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2021 Erik Abair
// SPDX-FileCopyrightText: 2026 XODK contributors

// Files and folders by name and by handle: attributes and times, deleting, creating folders, moving and copying, free
// space, the drive letters, and the information calls on a handle.

#include "runtime/win32/win32.h"

#include <cassert>
#include <cctype>
#include <cstring>
#include "runtime/kernel/kernel.h"
#include <windows.h>

using xodk::runtime::win32::OpenPath;
using xodk::runtime::win32::ScopedHandle;
using xodk::runtime::win32::SetLastErrorFromStatus;

namespace {

constexpr ULONG SHARE_ALL = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// The buffer CopyFileA copies through.
constexpr SIZE_T COPY_BUFFER_BYTES = 64 * 1024;

// The drive letters A: to Z:.
constexpr int DRIVE_LETTERS = 26;

// Records status as the last error and returns FALSE, for the calls below that end there.
BOOL Fail(NTSTATUS status)
{
    SetLastErrorFromStatus(status);
    return FALSE;
}

FILETIME FileTimeOf(LARGE_INTEGER time)
{
    FILETIME fileTime;
    fileTime.dwLowDateTime = time.LowPart;
    fileTime.dwHighDateTime = static_cast<DWORD>(time.HighPart);
    return fileTime;
}

LARGE_INTEGER KernelTimeOf(const FILETIME &fileTime)
{
    LARGE_INTEGER time;
    time.LowPart = fileTime.dwLowDateTime;
    time.HighPart = static_cast<LONG>(fileTime.dwHighDateTime);
    return time;
}

// Path's attributes, times and size, without opening it.
NTSTATUS QueryPathInformation(LPCSTR path, FILE_NETWORK_OPEN_INFORMATION *information)
{
    assert(path != nullptr);
    ANSI_STRING name;
    RtlInitAnsiString(&name, path);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    return NtQueryFullAttributesFile(&attributes, information);
}

NTSTATUS QueryHandleInformation(HANDLE file, FILE_NETWORK_OPEN_INFORMATION *information)
{
    IO_STATUS_BLOCK ioStatus;
    return NtQueryInformationFile(file, &ioStatus, information, sizeof(*information), FileNetworkOpenInformation);
}

// Marks an open file or folder to be deleted when its last handle closes.
NTSTATUS MarkForDeletion(HANDLE handle)
{
    FILE_DISPOSITION_INFORMATION disposition;
    disposition.DeleteFile = TRUE;
    IO_STATUS_BLOCK ioStatus;
    return NtSetInformationFile(handle, &ioStatus, &disposition, sizeof(disposition), FileDispositionInformation);
}

// Deletes the file or folder at path; options says which it must be.
BOOL DeletePath(LPCSTR path, ULONG options)
{
    assert(path != nullptr);
    ScopedHandle handle;
    NTSTATUS status = OpenPath(path, DELETE | SYNCHRONIZE, SHARE_ALL, options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT, handle);
    if (!NT_SUCCESS(status))
        return Fail(status);
    status = MarkForDeletion(handle.Get());
    if (!NT_SUCCESS(status))
        return Fail(status);
    status = handle.Close();
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

// The size of the volume path is on, for the free space calls. A path that does not exist is ERROR_PATH_NOT_FOUND.
bool QueryVolumeSize(LPCSTR path, FILE_FS_SIZE_INFORMATION *size)
{
    assert(path != nullptr);
    ScopedHandle folder;
    NTSTATUS status = OpenPath(path, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               FILE_SYNCHRONOUS_IO_NONALERT | FILE_DIRECTORY_FILE | FILE_OPEN_FOR_FREE_SPACE_QUERY, folder);
    if (NT_SUCCESS(status)) {
        IO_STATUS_BLOCK ioStatus;
        status = NtQueryVolumeInformationFile(folder.Get(), &ioStatus, size, sizeof(*size), FileFsSizeInformation);
    }
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        if (GetLastError() == ERROR_FILE_NOT_FOUND)
            SetLastError(ERROR_PATH_NOT_FOUND);
        return false;
    }
    return true;
}

// A cluster count as a DWORD, saturated.
DWORD SaturatedCount(LARGE_INTEGER count)
{
    return count.HighPart != 0 ? 0xFFFFFFFF : count.LowPart;
}

// Copies everything from source to target through buffer; false with the last error set when a read or write fails.
bool CopyContents(HANDLE source, HANDLE target, uint8_t *buffer)
{
    for (;;) {
        DWORD bytesRead;
        if (!ReadFile(source, buffer, COPY_BUFFER_BYTES, &bytesRead, nullptr))
            return false;
        if (bytesRead == 0)
            return true;
        const uint8_t *next = buffer;
        while (bytesRead > 0) {
            DWORD bytesWritten = 0;
            if (!WriteFile(target, next, bytesRead, &bytesWritten, nullptr))
                return false;
            bytesRead -= bytesWritten;
            next += bytesWritten;
        }
    }
}

}  // namespace

// --- Attributes and times

extern "C" DWORD GetFileAttributesA(LPCSTR path)
{
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryPathInformation(path, &information);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return INVALID_FILE_ATTRIBUTES;
    }
    return information.FileAttributes;
}

extern "C" BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID result)
{
    assert(level == GetFileExInfoStandard);
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryPathInformation(path, &information);
    if (!NT_SUCCESS(status))
        return Fail(status);
    auto *data = static_cast<LPWIN32_FILE_ATTRIBUTE_DATA>(result);
    data->dwFileAttributes = information.FileAttributes;
    data->ftCreationTime = FileTimeOf(information.CreationTime);
    data->ftLastAccessTime = FileTimeOf(information.LastAccessTime);
    data->ftLastWriteTime = FileTimeOf(information.LastWriteTime);
    data->nFileSizeHigh = static_cast<DWORD>(information.EndOfFile.HighPart);
    data->nFileSizeLow = information.EndOfFile.LowPart;
    return TRUE;
}

// Times of zero leave the file's times as they are.
extern "C" BOOL SetFileAttributesA(LPCSTR path, DWORD fileAttributes)
{
    assert(path != nullptr);
    ScopedHandle file;
    NTSTATUS status = OpenPath(path, FILE_WRITE_ATTRIBUTES | SYNCHRONIZE, SHARE_ALL, FILE_SYNCHRONOUS_IO_NONALERT, file);
    if (!NT_SUCCESS(status))
        return Fail(status);
    FILE_BASIC_INFORMATION basic;
    memset(&basic, 0, sizeof(basic));
    basic.FileAttributes = fileAttributes | FILE_ATTRIBUTE_NORMAL;
    IO_STATUS_BLOCK ioStatus;
    status = NtSetInformationFile(file.Get(), &ioStatus, &basic, sizeof(basic), FileBasicInformation);
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

extern "C" LONG CompareFileTime(const FILETIME *first, const FILETIME *second)
{
    assert(first != nullptr && second != nullptr);
    uint64_t firstTime = (static_cast<uint64_t>(first->dwHighDateTime) << 32) | first->dwLowDateTime;
    uint64_t secondTime = (static_cast<uint64_t>(second->dwHighDateTime) << 32) | second->dwLowDateTime;
    if (firstTime < secondTime)
        return -1;
    if (firstTime > secondTime)
        return 1;
    return 0;
}

extern "C" BOOL GetFileTime(HANDLE file, LPFILETIME creationTime, LPFILETIME lastAccessTime, LPFILETIME lastWriteTime)
{
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryHandleInformation(file, &information);
    if (!NT_SUCCESS(status))
        return Fail(status);
    if (creationTime != nullptr)
        *creationTime = FileTimeOf(information.CreationTime);
    if (lastAccessTime != nullptr)
        *lastAccessTime = FileTimeOf(information.LastAccessTime);
    if (lastWriteTime != nullptr)
        *lastWriteTime = FileTimeOf(information.LastWriteTime);
    return TRUE;
}

// A null time is left as it is.
extern "C" BOOL SetFileTime(HANDLE file, const FILETIME *creationTime, const FILETIME *lastAccessTime, const FILETIME *lastWriteTime)
{
    FILE_BASIC_INFORMATION basic;
    memset(&basic, 0, sizeof(basic));
    if (creationTime != nullptr)
        basic.CreationTime = KernelTimeOf(*creationTime);
    if (lastAccessTime != nullptr)
        basic.LastAccessTime = KernelTimeOf(*lastAccessTime);
    if (lastWriteTime != nullptr)
        basic.LastWriteTime = KernelTimeOf(*lastWriteTime);
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtSetInformationFile(file, &ioStatus, &basic, sizeof(basic), FileBasicInformation);
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

// --- Deleting, creating, moving and copying

namespace {

// Renames existingPath to newPath within a volume, replacing a file at newPath when replace is set.
BOOL RenamePath(LPCSTR existingPath, LPCSTR newPath, bool replace)
{
    ScopedHandle file;
    NTSTATUS status = OpenPath(existingPath, DELETE | SYNCHRONIZE, SHARE_ALL, FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT, file);
    if (!NT_SUCCESS(status))
        return Fail(status);
    FILE_RENAME_INFORMATION rename;
    rename.ReplaceIfExists = replace ? TRUE : FALSE;
    rename.RootDirectory = ObDosDevicesDirectory();
    RtlInitAnsiString(&rename.FileName, newPath);
    IO_STATUS_BLOCK ioStatus;
    status = NtSetInformationFile(file.Get(), &ioStatus, &rename, sizeof(rename), FileRenameInformation);
    if (NT_SUCCESS(status))
        status = file.Close();
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

}  // namespace

extern "C" BOOL DeleteFileA(LPCSTR path)
{
    return DeletePath(path, FILE_NON_DIRECTORY_FILE);
}

extern "C" BOOL RemoveDirectoryA(LPCSTR path)
{
    return DeletePath(path, FILE_DIRECTORY_FILE);
}

extern "C" BOOL CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES)
{
    ANSI_STRING name;
    RtlInitAnsiString(&name, path);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    ScopedHandle folder;
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtCreateFile(folder.Receive(), FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes, &ioStatus, nullptr, FILE_ATTRIBUTE_NORMAL,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE, FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(status))
        status = folder.Close();
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

// Renames within a volume; the target must not exist.
extern "C" BOOL MoveFileA(LPCSTR existingPath, LPCSTR newPath)
{
    return RenamePath(existingPath, newPath, false);
}

// MOVEFILE_REPLACE_EXISTING replaces a file (not a folder) at newPath; MOVEFILE_COPY_ALLOWED moves a file to another
// volume by copying it and deleting the original. Renames are written at once, so MOVEFILE_WRITE_THROUGH changes nothing.
extern "C" BOOL MoveFileExA(LPCSTR existingPath, LPCSTR newPath, DWORD flags)
{
    bool replace = (flags & MOVEFILE_REPLACE_EXISTING) != 0;
    if (RenamePath(existingPath, newPath, replace))
        return TRUE;
    if (GetLastError() != ERROR_NOT_SAME_DEVICE || (flags & MOVEFILE_COPY_ALLOWED) == 0)
        return FALSE;
    if (!CopyFileA(existingPath, newPath, replace ? FALSE : TRUE))
        return FALSE;
    return DeleteFileA(existingPath);
}

// The copy gets the source's attributes and last write time. A copy that fails part-way is deleted.
extern "C" BOOL CopyFileA(LPCSTR existingPath, LPCSTR newPath, BOOL failIfExists)
{
    HANDLE opened = CreateFileA(existingPath, FILE_GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (opened == INVALID_HANDLE_VALUE)
        return FALSE;
    ScopedHandle source;
    *source.Receive() = opened;
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryHandleInformation(source.Get(), &information);
    if (!NT_SUCCESS(status))
        return Fail(status);

    ANSI_STRING targetName;
    RtlInitAnsiString(&targetName, newPath);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &targetName, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    ScopedHandle target;
    IO_STATUS_BLOCK ioStatus;
    status = NtCreateFile(target.Receive(), FILE_GENERIC_WRITE, &attributes, &ioStatus, &information.AllocationSize, information.FileAttributes, 0,
                          failIfExists ? FILE_CREATE : FILE_SUPERSEDE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY);
    if (!NT_SUCCESS(status))
        return Fail(status);

    PVOID buffer = nullptr;
    SIZE_T bufferBytes = COPY_BUFFER_BYTES;
    status = NtAllocateVirtualMemory(&buffer, 0, &bufferBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(status))
        return Fail(status);
    bool copied = CopyContents(source.Get(), target.Get(), static_cast<uint8_t *>(buffer));
    bufferBytes = 0;
    NtFreeVirtualMemory(&buffer, &bufferBytes, MEM_RELEASE);
    if (!copied) {
        MarkForDeletion(target.Get());
        return FALSE;
    }

    FILE_BASIC_INFORMATION basic;
    memset(&basic, 0, sizeof(basic));
    basic.LastWriteTime = information.LastWriteTime;
    basic.FileAttributes = information.FileAttributes;
    status = NtSetInformationFile(target.Get(), &ioStatus, &basic, sizeof(basic), FileBasicInformation);
    if (NT_SUCCESS(status))
        status = source.Close();
    if (NT_SUCCESS(status))
        status = target.Close();
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

// --- Free space

extern "C" BOOL GetDiskFreeSpaceExA(LPCSTR path, PULARGE_INTEGER freeBytesForCaller, PULARGE_INTEGER totalBytes, PULARGE_INTEGER freeBytes)
{
    FILE_FS_SIZE_INFORMATION size;
    if (!QueryVolumeSize(path, &size))
        return FALSE;
    ULONGLONG clusterBytes = static_cast<ULONGLONG>(size.BytesPerSector) * size.SectorsPerAllocationUnit;
    ULONGLONG total = clusterBytes * size.TotalAllocationUnits.QuadPart;
    ULONGLONG available = clusterBytes * size.AvailableAllocationUnits.QuadPart;
    if (freeBytesForCaller != nullptr)
        freeBytesForCaller->QuadPart = available;
    if (totalBytes != nullptr)
        totalBytes->QuadPart = total;
    if (freeBytes != nullptr)
        freeBytes->QuadPart = available;
    return TRUE;
}

extern "C" BOOL GetDiskFreeSpaceA(LPCSTR rootPath, LPDWORD sectorsPerCluster, LPDWORD bytesPerSector, LPDWORD freeClusters, LPDWORD totalClusters)
{
    FILE_FS_SIZE_INFORMATION size;
    if (!QueryVolumeSize(rootPath, &size))
        return FALSE;
    if (sectorsPerCluster != nullptr)
        *sectorsPerCluster = size.SectorsPerAllocationUnit;
    if (bytesPerSector != nullptr)
        *bytesPerSector = size.BytesPerSector;
    if (freeClusters != nullptr)
        *freeClusters = SaturatedCount(size.AvailableAllocationUnits);
    if (totalClusters != nullptr)
        *totalClusters = SaturatedCount(size.TotalAllocationUnits);
    return TRUE;
}

// --- Drive letters

// A bit for each drive letter the kernel's \?? directory has a link for (bit 0 A:). On success the last error is
// ERROR_SUCCESS, so that no drives can be told from a failure.
extern "C" DWORD GetLogicalDrives(VOID)
{
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, nullptr, OBJ_CASE_INSENSITIVE, ObDosDevicesDirectory(), nullptr);
    ScopedHandle directory;
    NTSTATUS status = NtOpenDirectoryObject(directory.Receive(), &attributes);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return 0;
    }
    // Room for any name in the directory ("CdRom0:"), so that no query depends on whether a kernel moves past an entry
    // that did not fit.
    struct {
        OBJECT_DIRECTORY_INFORMATION information;
        CHAR nameRest[64];
    } entry;
    DWORD drives = 0;
    ULONG index = 0;
    for (;;) {
        status = NtQueryDirectoryObject(directory.Get(), &entry, sizeof(entry), index == 0 ? TRUE : FALSE, &index, nullptr);
        if (status == STATUS_NO_MORE_ENTRIES)
            break;
        // A name too long for the buffer is not a drive letter.
        if (status == STATUS_BUFFER_TOO_SMALL)
            continue;
        if (!NT_SUCCESS(status)) {
            SetLastErrorFromStatus(status);
            return 0;
        }
        const OBJECT_STRING &name = entry.information.Name;
        if (name.Length != 2 || name.Buffer[1] != ':' || !isalpha(static_cast<unsigned char>(name.Buffer[0])))
            continue;
        drives |= 1u << (toupper(static_cast<unsigned char>(name.Buffer[0])) - 'A');
    }
    SetLastError(ERROR_SUCCESS);
    return drives;
}

// "C:\", "D:\", ... each with its terminator, then an empty string. Returns the length without the last terminator, or
// the size needed when bufferLength is too small.
extern "C" DWORD GetLogicalDriveStringsA(DWORD bufferLength, LPSTR buffer)
{
    DWORD drives = GetLogicalDrives();
    if (drives == 0 && GetLastError() != ERROR_SUCCESS)
        return 0;
    DWORD length = 4 * __builtin_popcount(drives);
    if (bufferLength == 0 || bufferLength < length)
        return length + 1;
    for (int letter = 0; letter < DRIVE_LETTERS; letter++) {
        if ((drives & (1u << letter)) == 0)
            continue;
        *buffer++ = static_cast<char>('A' + letter);
        *buffer++ = ':';
        *buffer++ = '\\';
        *buffer++ = '\0';
    }
    *buffer = '\0';
    return length;
}

// --- Information by handle

// Basic, disposition, allocation and end-of-file information map to the kernel's classes; renaming (which takes wide
// names) and I/O priority hints are not supported.
extern "C" BOOL SetFileInformationByHandle(HANDLE file, FILE_INFO_BY_HANDLE_CLASS informationClass, LPVOID information, DWORD size)
{
    FILE_INFORMATION_CLASS kernelClass;
    switch (informationClass) {
    case FileBasicInfo:
        kernelClass = FileBasicInformation;
        break;
    case FileDispositionInfo:
        kernelClass = FileDispositionInformation;
        break;
    case FileAllocationInfo:
        kernelClass = FileAllocationInformation;
        break;
    case FileEndOfFileInfo:
        kernelClass = FileEndOfFileInformation;
        break;
    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtSetInformationFile(file, &ioStatus, information, size, kernelClass);
    if (!NT_SUCCESS(status))
        return Fail(status);
    return TRUE;
}

// Basic, standard and attribute-tag information, from the kernel's network-open information, which every file system
// on the console answers. FATX has no links and no reparse points: the link count is 1 and the reparse tag 0.
extern "C" BOOL GetFileInformationByHandleEx(HANDLE file, FILE_INFO_BY_HANDLE_CLASS informationClass, LPVOID result, DWORD size)
{
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryHandleInformation(file, &information);
    if (!NT_SUCCESS(status))
        return Fail(status);
    switch (informationClass) {
    case FileBasicInfo: {
        if (size < sizeof(FILE_BASIC_INFO))
            break;
        auto *basic = static_cast<PFILE_BASIC_INFO>(result);
        basic->CreationTime = information.CreationTime;
        basic->LastAccessTime = information.LastAccessTime;
        basic->LastWriteTime = information.LastWriteTime;
        basic->ChangeTime = information.ChangeTime;
        basic->FileAttributes = information.FileAttributes;
        return TRUE;
    }
    case FileStandardInfo: {
        if (size < sizeof(FILE_STANDARD_INFO))
            break;
        auto *standard = static_cast<PFILE_STANDARD_INFO>(result);
        standard->AllocationSize = information.AllocationSize;
        standard->EndOfFile = information.EndOfFile;
        standard->NumberOfLinks = 1;
        standard->DeletePending = FALSE;
        standard->Directory = (information.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? TRUE : FALSE;
        return TRUE;
    }
    case FileAttributeTagInfo: {
        if (size < sizeof(FILE_ATTRIBUTE_TAG_INFO))
            break;
        auto *tag = static_cast<PFILE_ATTRIBUTE_TAG_INFO>(result);
        tag->FileAttributes = information.FileAttributes;
        tag->ReparseTag = 0;
        return TRUE;
    }
    default:
        break;
    }
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

// FATX has no links, so the link count is 1.
extern "C" BOOL GetFileInformationByHandle(HANDLE file, LPBY_HANDLE_FILE_INFORMATION result)
{
    assert(result != nullptr);
    FILE_NETWORK_OPEN_INFORMATION information;
    NTSTATUS status = QueryHandleInformation(file, &information);
    IO_STATUS_BLOCK ioStatus;
    FILE_FS_VOLUME_INFORMATION volume;
    if (NT_SUCCESS(status))
        status = NtQueryVolumeInformationFile(file, &ioStatus, &volume, sizeof(volume), FileFsVolumeInformation);
    FILE_INTERNAL_INFORMATION internal;
    if (NT_SUCCESS(status))
        status = NtQueryInformationFile(file, &ioStatus, &internal, sizeof(internal), FileInternalInformation);
    if (!NT_SUCCESS(status))
        return Fail(status);
    result->dwFileAttributes = information.FileAttributes;
    result->ftCreationTime = FileTimeOf(information.CreationTime);
    result->ftLastAccessTime = FileTimeOf(information.LastAccessTime);
    result->ftLastWriteTime = FileTimeOf(information.LastWriteTime);
    result->dwVolumeSerialNumber = volume.VolumeSerialNumber;
    result->nFileSizeHigh = static_cast<DWORD>(information.EndOfFile.HighPart);
    result->nFileSizeLow = information.EndOfFile.LowPart;
    result->nFileIndexHigh = static_cast<DWORD>(internal.IndexNumber.HighPart);
    result->nFileIndexLow = internal.IndexNumber.LowPart;
    result->nNumberOfLinks = 1;
    return TRUE;
}
