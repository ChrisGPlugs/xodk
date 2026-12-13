// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2020 Kosmas Raptis
// SPDX-FileCopyrightText: 2026 XODK contributors

// Drive letters: the kernel's symbolic links in \?? (\??\D: -> \Device\CdRom0), made, removed and looked up, and D:
// mapped to the running title's folder at start.

#include "console/storage/storage_private.h"

#include "runtime/kernel/kernel.h"
#include <xodk/console/storage.hpp>
#include <xodk/debug/output.hpp>
#include <xodk/title/title.hpp>
#include <algorithm>
#include <cstddef>
#include <string>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <windows.h>

namespace xodk::console::storage {

namespace {

// The kernel path of a drive letter's link: "\??\D:" and its terminator.
constexpr size_t LINK_NAME_BYTES = 7;

// Writes driveLetter's link name into name.
void NameOfDrive(char driveLetter, char (&name)[LINK_NAME_BYTES])
{
    snprintf(name, sizeof(name), "\\??\\%c:", driveLetter);
}

// What MountTitleDrive did, for DescribeTitleDrive.
char titleDriveReport[MAX_PATH + 64] = "D: was not mapped by the start-up";

}  // namespace

bool IsDriveMounted(char driveLetter)
{
    char name[LINK_NAME_BYTES];
    NameOfDrive(driveLetter, name);
    ANSI_STRING linkName;
    RtlInitAnsiString(&linkName, name);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &linkName, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    HANDLE link;
    if (!NT_SUCCESS(NtOpenSymbolicLinkObject(&link, &attributes)))
        return false;
    NtClose(link);
    return true;
}

bool MountDrive(char driveLetter, const char *devicePath)
{
    char name[LINK_NAME_BYTES];
    NameOfDrive(driveLetter, name);
    ANSI_STRING linkName;
    RtlInitAnsiString(&linkName, name);
    ANSI_STRING target;
    RtlInitAnsiString(&target, devicePath);
    NTSTATUS status = IoCreateSymbolicLink(&linkName, &target);
    if (!NT_SUCCESS(status)) {
        SetLastError(RtlNtStatusToDosError(status));
        return false;
    }
    return true;
}

bool UnmountDrive(char driveLetter)
{
    char name[LINK_NAME_BYTES];
    NameOfDrive(driveLetter, name);
    ANSI_STRING linkName;
    RtlInitAnsiString(&linkName, name);
    NTSTATUS status = IoDeleteSymbolicLink(&linkName);
    if (!NT_SUCCESS(status)) {
        SetLastError(RtlNtStatusToDosError(status));
        return false;
    }
    return true;
}

std::string GetDriveTarget(char driveLetter)
{
    char name[LINK_NAME_BYTES];
    NameOfDrive(driveLetter, name);
    ANSI_STRING linkName;
    RtlInitAnsiString(&linkName, name);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &linkName, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    HANDLE link;
    if (!NT_SUCCESS(NtOpenSymbolicLinkObject(&link, &attributes)))
        return {};
    char buffer[MAX_PATH];
    ANSI_STRING target;
    target.Buffer = buffer;
    target.Length = 0;
    target.MaximumLength = sizeof(buffer);
    NTSTATUS status = NtQuerySymbolicLinkObject(link, &target, nullptr);
    NtClose(link);
    if (!NT_SUCCESS(status))
        return {};
    return std::string(buffer, target.Length);
}

void MountTitleDrive()
{
    char folder[MAX_PATH];
    if (!title::GetImagePath(folder, sizeof(folder))) {
        snprintf(titleDriveReport, sizeof(titleDriveReport), "D: not mapped: the title's path is too long");
        debug::output::Print("XODK: %s\n", titleDriveReport);
        return;
    }
    const bool found = IsDriveMounted('D');
    // A title started from the disc keeps D: as the disc, as the kernel links it.
    constexpr char DISC_DEVICE[] = "\\Device\\CdRom0\\";
    if (strncasecmp(folder, DISC_DEVICE, sizeof(DISC_DEVICE) - 1) == 0 && found) {
        snprintf(titleDriveReport, sizeof(titleDriveReport), "D: is the disc");
        debug::output::Print("XODK: %s\n", titleDriveReport);
        return;
    }
    // The image's folder, without its last '\' (the kernel adds one between a link's target and the rest of a path).
    char *lastSeparator = strrchr(folder, '\\');
    if (lastSeparator == nullptr) {
        snprintf(titleDriveReport, sizeof(titleDriveReport), "D: not mapped: the title's path %s has no folder", folder);
        debug::output::Print("XODK: %s\n", titleDriveReport);
        return;
    }
    *lastSeparator = '\0';
    // A D: left by whatever started the title is replaced: it may be another folder's, or a link whose folder is gone
    // (IsDriveMounted only sees that the link exists). A title the kernel starts as the dashboard finds none.
    if (found)
        static_cast<void>(UnmountDrive('D'));
    if (MountDrive('D', folder)) {
        snprintf(titleDriveReport, sizeof(titleDriveReport), "D: is %s%s", folder, found ? " (replaced the D: found)" : "");
    } else {
        snprintf(titleDriveReport, sizeof(titleDriveReport), "D: could not be mapped to %s (error %lu)", folder,
                 static_cast<unsigned long>(GetLastError()));
    }
    debug::output::Print("XODK: %s\n", titleDriveReport);
}

namespace {

// The hard disk's partitions and the letters they usually have.
struct HardDiskDrive {
    char letter;
    int partition;
};
constexpr HardDiskDrive HARD_DISK_DRIVES[] = {{'E', 1}, {'C', 2}, {'X', 3}, {'Y', 4}, {'Z', 5}, {'F', 6}, {'G', 7}};

// Opens the top folder of a kernel path (a partition, "\Device\Harddisk0\Partition6\", or a drive, "\??\F:\"):
// that mounts its file system, so it fails when the partition is missing or holds nothing the kernel can read.
bool OpenTopFolder(const char *path, HANDLE *folder)
{
    ANSI_STRING name;
    RtlInitAnsiString(&name, path);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtOpenFile(folder, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes, &ioStatus, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    return NT_SUCCESS(status);
}

}  // namespace

std::string MountHardDiskDrives()
{
    std::string letters;
    for (const HardDiskDrive &drive : HARD_DISK_DRIVES) {
        char device[40];
        snprintf(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", drive.partition);
        HANDLE folder;
        if (!OpenTopFolder(device, &folder))
            continue;
        NtClose(folder);
        if (IsDriveMounted(drive.letter) || MountDrive(drive.letter, device))
            letters += drive.letter;
    }
    return letters;
}

std::string GetFileSystemName(const char *path)
{
    if (path == nullptr || path[0] == '\0')
        return {};
    char top[8];
    snprintf(top, sizeof(top), "\\??\\%c:\\", path[0]);
    HANDLE folder;
    if (!OpenTopFolder(top, &folder))
        return {};
    // The attributes, then the name: room for 32 characters.
    alignas(FILE_FS_ATTRIBUTE_INFORMATION) unsigned char buffer[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + 32];
    auto *information = reinterpret_cast<FILE_FS_ATTRIBUTE_INFORMATION *>(buffer);
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtQueryVolumeInformationFile(folder, &ioStatus, information, sizeof(buffer), FileFsAttributeInformation);
    NtClose(folder);
    if (!NT_SUCCESS(status))
        return {};
    size_t length = std::min<size_t>(information->FileSystemNameLength, sizeof(buffer) - offsetof(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName));
    std::string name(reinterpret_cast<const char *>(information->FileSystemName), length);
    // Newer OXOS names exFAT "exFAT"; older OXOS (and its show_exfat_as_fatx setting) answers "FATX", as retail titles
    // expect of the hard disk, but takes names of up to 255 characters where FATX takes 42, which tells the two apart.
    constexpr LONG FATX_LONGEST_NAME = 42;
    if (name == "FATX" && information->MaximumComponentNameLength > FATX_LONGEST_NAME)
        return "exFAT";
    return name;
}

const char *DescribeTitleDrive()
{
    return titleDriveReport;
}

}  // namespace xodk::console::storage
