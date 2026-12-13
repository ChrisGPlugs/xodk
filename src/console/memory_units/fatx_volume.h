// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Reading a FATX volume (console/storage/fatx.h, https://xboxdevwiki.net/FATX) through a function that reads its
// sectors: a memory unit's, or an image's in the host tests (tests/memory_units_host). Read-only: folders are listed
// and files read, nothing is written.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <xodk/console/memory_units.hpp>
#include <xodk/console/storage.hpp>

namespace xodk::console::memory_units {

// Reads sectorCount sectors of SECTOR_BYTES from firstSector into buffer; false when the device could not.
using SectorReader = bool (*)(void *context, uint32_t firstSector, uint32_t sectorCount, void *buffer);

class FATXVolume {
public:
    // Reads the superblock at the device's first sector, for a device of deviceSectors sectors. False when there is no
    // FATX volume there, or its layout does not fit the device.
    [[nodiscard]] bool Open(SectorReader reader, void *context, uint32_t deviceSectors);

    // The folder at path ("\" or "" for the top, "\Saves\Title", "/" also separates), as storage::ListDirectory does.
    [[nodiscard]] storage::ListResult ListDirectory(const char *path, std::vector<storage::DirectoryEntry> *entries);

    // The file at path, whole; at most maxBytes (TOO_LARGE above). contents is replaced; on failure it is left empty.
    [[nodiscard]] ReadFileResult ReadFile(const char *path, size_t maxBytes, std::vector<uint8_t> *contents);

    // What made the last call fail when the volume itself was at fault (no superblock, a folder entry that is not one),
    // with the volume's layout; empty when nothing did.
    [[nodiscard]] const std::string &Problem() const
    {
        return problem;
    }

private:
    // An entry as a directory cluster stores it, with what lookups need.
    struct Entry {
        storage::DirectoryEntry entry;
        uint32_t firstCluster;
    };

    // Sets Problem() from a printf format.
    [[gnu::format(printf, 2, 3)]] void Describe(const char *format, ...);
    // The cluster table entry of cluster, or 0 when it cannot be read.
    uint32_t NextCluster(uint32_t cluster);
    // Whether cluster is a cluster of the volume's data area.
    bool IsDataCluster(uint32_t cluster) const;
    // Reads count whole clusters from cluster on into buffer.
    bool ReadClusters(uint32_t cluster, uint32_t count, void *buffer);
    // The entries of the folder whose chain starts at firstCluster; false when a cluster could not be read or holds an
    // entry whose name is not FATX text.
    bool ReadDirectory(uint32_t firstCluster, std::vector<Entry> *entries);
    // Follows path from the top folder; false when a part is missing or a file is followed into. The top folder is an
    // entry with isDirectory and the root cluster.
    bool Find(const char *path, Entry *found, storage::ListResult *failure);

    SectorReader reader = nullptr;   // the device's sectors
    void *context = nullptr;         // passed to reader
    uint32_t sectorsPerCluster = 0;  // from the superblock
    uint32_t rootCluster = 0;        // the top folder's first cluster
    uint32_t clusterCount = 0;       // entries in the cluster table, the two reserved ones included
    bool wideTable = false;          // 32-bit cluster table entries (65520 clusters or more), else 16-bit
    uint32_t tableSector = 0;        // the cluster table's first sector
    uint32_t dataSector = 0;         // cluster 1's first sector
    std::vector<uint8_t> tableCache; // one sector of the cluster table, the one last read
    uint32_t cachedSector = UINT32_MAX; // which sector tableCache holds
    std::string problem;             // Problem()
};

}  // namespace xodk::console::memory_units
