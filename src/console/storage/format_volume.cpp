// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2021 GXTX
// SPDX-FileCopyrightText: 2026 XODK contributors

// Formatting a partition as FATX (system/storage/fatx.h): the superblock, a cluster table with only the root directory's
// cluster in use, and an empty root directory, written a sector-aligned page at a time with unbuffered writes, then the
// volume dismounted so the file system driver mounts the new one on its next open.

#include "console/storage/fatx.h"

#include <cstdlib>
#include <cstring>
#include "runtime/kernel/kernel.h"
#include <xodk/console/storage.hpp>
#include <windows.h>

namespace xodk::console::storage {

namespace {

// The cluster table's first two entries: the media descriptor, and the root directory's cluster as the end of its chain.
constexpr uint16_t FATX16_MEDIA_ENTRY = 0xFFF8;
constexpr uint16_t FATX16_END_OF_CHAIN = 0xFFFF;
constexpr uint32_t FATX32_MEDIA_ENTRY = 0xFFFFFFF8;
constexpr uint32_t FATX32_END_OF_CHAIN = 0xFFFFFFFF;

// A directory cluster filled with this byte has no entries.
constexpr uint8_t EMPTY_DIRECTORY_BYTE = 0xFF;

// An open volume, closed (and dismounted once written) when it goes out of scope.
class OpenVolume {
public:
    OpenVolume() = default;
    OpenVolume(const OpenVolume &) = delete;
    OpenVolume &operator=(const OpenVolume &) = delete;

    ~OpenVolume()
    {
        if (handle == nullptr)
            return;
        IO_STATUS_BLOCK ioStatus;
        if (written)
            NtFsControlFile(handle, nullptr, nullptr, nullptr, &ioStatus, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0);
        NtClose(handle);
    }

    HANDLE handle = nullptr;
    bool written = false;
};

// Records status as the thread's last error and returns false.
bool Fail(NTSTATUS status)
{
    SetLastError(RtlNtStatusToDosError(status));
    return false;
}

// Writes totalBytes from offset on, bufferBytes at a time from buffer, advancing offset. With clearAfterWrite, the buffer
// is zeroed after each write, so only the first write has its contents.
NTSTATUS WriteRepeated(HANDLE volume, uint8_t *buffer, uint32_t bufferBytes, uint32_t totalBytes, LARGE_INTEGER &offset, bool clearAfterWrite)
{
    IO_STATUS_BLOCK ioStatus;
    for (uint32_t remaining = totalBytes; remaining > 0; remaining -= bufferBytes) {
        NTSTATUS status = NtWriteFile(volume, nullptr, nullptr, nullptr, &ioStatus, buffer, bufferBytes, &offset);
        if (!NT_SUCCESS(status))
            return status;
        offset.QuadPart += bufferBytes;
        if (clearAfterWrite)
            memset(buffer, 0, bufferBytes);
    }
    return STATUS_SUCCESS;
}

}  // namespace

bool FormatFATXVolume(const char *volumePath, uint32_t bytesPerCluster)
{
    if (bytesPerCluster == 0)
        bytesPerCluster = DEFAULT_CLUSTER_BYTES;

    ANSI_STRING path;
    RtlInitAnsiString(&path, volumePath);
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &path, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    IO_STATUS_BLOCK ioStatus;
    OpenVolume volume;
    NTSTATUS status = NtOpenFile(&volume.handle, SYNCHRONIZE | FILE_READ_DATA | FILE_WRITE_DATA, &attributes, &ioStatus, 0,
                                 FILE_SYNCHRONOUS_IO_NONALERT | FILE_NO_INTERMEDIATE_BUFFERING);
    if (!NT_SUCCESS(status)) {
        volume.handle = nullptr;
        return Fail(status);
    }

    // The disk's sector size, and the partition's length.
    DISK_GEOMETRY geometry;
    status = NtDeviceIoControlFile(volume.handle, nullptr, nullptr, nullptr, &ioStatus, IOCTL_DISK_GET_DRIVE_GEOMETRY, nullptr, 0, &geometry,
                                   sizeof(geometry));
    if (!NT_SUCCESS(status))
        return Fail(status);
    PARTITION_INFORMATION partition;
    status = NtDeviceIoControlFile(volume.handle, nullptr, nullptr, nullptr, &ioStatus, IOCTL_DISK_GET_PARTITION_INFO, nullptr, 0, &partition,
                                   sizeof(partition));
    if (!NT_SUCCESS(status))
        return Fail(status);

    // Every write is a whole number of pages and of sectors.
    uint32_t alignment = ROUND_TO_PAGES(geometry.BytesPerSector);
    if (bytesPerCluster < alignment)
        bytesPerCluster = alignment;
    uint32_t superblockBytes = alignment > PAGE_SIZE ? alignment : PAGE_SIZE;
    uint64_t partitionBytes = partition.PartitionLength.QuadPart;
    uint32_t clusterCount = static_cast<uint32_t>(partitionBytes / bytesPerCluster) + 1;
    bool smallTable = clusterCount < FATX32_FIRST_CLUSTER_COUNT;
    uint32_t clusterTableBytes = clusterCount * (smallTable ? sizeof(uint16_t) : sizeof(uint32_t));
    clusterTableBytes = (clusterTableBytes + alignment - 1) & ~(alignment - 1);
    // The superblock, the cluster table and the root directory must fit.
    if (superblockBytes + clusterTableBytes + bytesPerCluster >= partitionBytes) {
        SetLastError(ERROR_DISK_FULL);
        return false;
    }

    uint8_t *buffer = static_cast<uint8_t *>(malloc(alignment));
    if (buffer == nullptr)
        return Fail(STATUS_INSUFFICIENT_RESOURCES);
    volume.written = true;

    // The superblock, padded with 0xFF in its first page and zeros after it.
    memset(buffer, 0xFF, alignment);
    auto *superblock = reinterpret_cast<FatxSuperblock *>(buffer);
    superblock->signature = FATX_SIGNATURE;
    superblock->sectorsPerCluster = bytesPerCluster / geometry.BytesPerSector;
    superblock->rootDirectoryCluster = 1;
    superblock->unused = 0;
    // A volume's identifier is the time it was formatted, as the dashboard makes it.
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    superblock->volumeId = now.LowPart;
    LARGE_INTEGER offset;
    offset.QuadPart = 0;
    status = WriteRepeated(volume.handle, buffer, alignment, superblockBytes, offset, true);

    // The cluster table (the buffer is all zeros now): the media entry and the root directory's one-cluster chain, then
    // free clusters.
    if (NT_SUCCESS(status)) {
        if (smallTable) {
            uint16_t entries[2] = {FATX16_MEDIA_ENTRY, FATX16_END_OF_CHAIN};
            memcpy(buffer, entries, sizeof(entries));
        } else {
            uint32_t entries[2] = {FATX32_MEDIA_ENTRY, FATX32_END_OF_CHAIN};
            memcpy(buffer, entries, sizeof(entries));
        }
        offset.QuadPart = superblockBytes;
        status = WriteRepeated(volume.handle, buffer, alignment, clusterTableBytes, offset, true);
    }

    // The root directory, empty.
    if (NT_SUCCESS(status)) {
        memset(buffer, EMPTY_DIRECTORY_BYTE, alignment);
        status = WriteRepeated(volume.handle, buffer, alignment, bytesPerCluster, offset, false);
    }

    free(buffer);
    if (!NT_SUCCESS(status))
        return Fail(status);
    return true;
}

}  // namespace xodk::console::storage
