// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Reading a FATX volume through its sectors (https://xboxdevwiki.net/FATX), laid out as console/storage/format_volume.cpp
// writes one: a 4 KiB superblock, then the cluster table (one entry per cluster plus one, 16-bit below 65520 clusters,
// 32-bit above, rounded up to 4 KiB), then the clusters, numbered from 1; the top folder starts at the cluster the
// superblock names. A folder is a chain of clusters of 64-byte entries.

#include "console/memory_units/fatx_volume.h"

#include "console/storage/fatx.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <strings.h>
#include <utility>

namespace xodk::console::memory_units {

namespace {

constexpr uint32_t SUPERBLOCK_BYTES = 4096;
constexpr uint32_t TABLE_ALIGNMENT = 4096;
// The longest folder chain followed, in clusters: a damaged table must not loop for ever.
constexpr uint32_t MAX_FOLDER_CLUSTERS = 4096;

// A folder entry as a cluster stores it.
struct [[gnu::packed]] FATXDirectoryEntry {
    uint8_t nameLength;  // also marks the end of the folder (0x00, 0xFF) and deleted entries (0xE5)
    uint8_t attributes;
    char name[42];
    uint32_t firstCluster;
    uint32_t size;
    uint16_t modifiedTime;  // FAT time and date, the year counted from 2000
    uint16_t modifiedDate;
    uint16_t createdTime;
    uint16_t createdDate;
    uint16_t accessedTime;
    uint16_t accessedDate;
};

static_assert(sizeof(FATXDirectoryEntry) == 64);

constexpr uint8_t END_OF_FOLDER = 0x00;
constexpr uint8_t END_OF_FOLDER_ERASED = 0xFF;
constexpr uint8_t DELETED_ENTRY = 0xE5;
constexpr uint8_t ATTRIBUTE_READ_ONLY = 0x01;
constexpr uint8_t ATTRIBUTE_HIDDEN = 0x02;
constexpr uint8_t ATTRIBUTE_DIRECTORY = 0x10;
constexpr size_t MAX_NAME_LENGTH = 42;

// FATX names hold printable ASCII other than "*/:<>?\| (https://xboxdevwiki.net/FATX). A name with any other byte
// means the folder's cluster does not hold a folder (a wrong cluster, or data that never arrived), and its listing fails
// instead of showing it.
bool IsValidName(const char *name, size_t length)
{
    for (size_t index = 0; index < length; index++) {
        auto character = static_cast<unsigned char>(name[index]);
        if (character < 0x20 || character > 0x7E || std::string_view("\"*/:<>?\\|").find(static_cast<char>(character)) != std::string_view::npos)
            return false;
    }
    return length > 0;
}

// Days from 1970-01-01 to the given date of the proleptic Gregorian calendar.
int64_t DaysSince1970(int year, unsigned month, unsigned day)
{
    year -= month <= 2 ? 1 : 0;
    int64_t era = (year >= 0 ? year : year - 399) / 400;
    unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
    unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
}

// A FAT date and time as seconds since 1970 (UTC); 0 when the date is not set or not valid.
int64_t SecondsOf(uint16_t date, uint16_t time)
{
    unsigned day = date & 0x1F;
    unsigned month = (date >> 5) & 0x0F;
    int year = 2000 + (date >> 9);
    if (date == 0 || day == 0 || month == 0 || month > 12)
        return 0;
    int64_t seconds = DaysSince1970(year, month, day) * 86400;
    return seconds + (time >> 11) * 3600 + ((time >> 5) & 0x3F) * 60 + (time & 0x1F) * 2;
}

// The next part of path from position on, after any separators; empty at the end.
std::string_view NextPart(const char *path, size_t *position)
{
    while (path[*position] == '\\' || path[*position] == '/')
        (*position)++;
    size_t start = *position;
    while (path[*position] != '\0' && path[*position] != '\\' && path[*position] != '/')
        (*position)++;
    return std::string_view(path + start, *position - start);
}

}  // namespace

// --- Problems

void FATXVolume::Describe(const char *format, ...)
{
    char text[256];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    problem = text;
}

// --- Opening

bool FATXVolume::Open(SectorReader sectorReader, void *readerContext, uint32_t deviceSectors)
{
    reader = sectorReader;
    context = readerContext;
    cachedSector = UINT32_MAX;
    problem.clear();
    std::vector<uint8_t> sector(SECTOR_BYTES);
    if (deviceSectors == 0 || !reader(context, 0, 1, sector.data()))
        return false;
    storage::FatxSuperblock superblock;
    memcpy(&superblock, sector.data(), sizeof(superblock));
    if (superblock.signature != storage::FATX_SIGNATURE || superblock.sectorsPerCluster == 0 || superblock.sectorsPerCluster > 1024) {
        Describe("no FATX superblock (signature %08lx, %lu sectors a cluster)", static_cast<unsigned long>(superblock.signature),
                 static_cast<unsigned long>(superblock.sectorsPerCluster));
        return false;
    }
    sectorsPerCluster = superblock.sectorsPerCluster;
    rootCluster = superblock.rootDirectoryCluster;
    uint64_t deviceBytes = static_cast<uint64_t>(deviceSectors) * SECTOR_BYTES;
    uint64_t clusterBytes = static_cast<uint64_t>(sectorsPerCluster) * SECTOR_BYTES;
    clusterCount = static_cast<uint32_t>(deviceBytes / clusterBytes) + 1;
    wideTable = clusterCount >= storage::FATX32_FIRST_CLUSTER_COUNT;
    uint64_t tableBytes = static_cast<uint64_t>(clusterCount) * (wideTable ? 4 : 2);
    tableBytes = (tableBytes + TABLE_ALIGNMENT - 1) & ~static_cast<uint64_t>(TABLE_ALIGNMENT - 1);
    tableSector = SUPERBLOCK_BYTES / SECTOR_BYTES;
    uint64_t data = tableSector + tableBytes / SECTOR_BYTES;
    dataSector = static_cast<uint32_t>(data);
    if (data + sectorsPerCluster > deviceSectors || !IsDataCluster(rootCluster)) {
        Describe("the FATX layout does not fit %lu sectors: %lu sectors a cluster, top folder at cluster %lu", static_cast<unsigned long>(deviceSectors),
                 static_cast<unsigned long>(sectorsPerCluster), static_cast<unsigned long>(rootCluster));
        return false;
    }
    return true;
}

// --- Clusters

bool FATXVolume::IsDataCluster(uint32_t cluster) const
{
    if (cluster == 0 || cluster >= clusterCount)
        return false;
    uint64_t lastSector = dataSector + static_cast<uint64_t>(cluster) * sectorsPerCluster;
    return lastSector <= UINT32_MAX;
}

uint32_t FATXVolume::NextCluster(uint32_t cluster)
{
    uint32_t entryBytes = wideTable ? 4 : 2;
    uint64_t offset = static_cast<uint64_t>(cluster) * entryBytes;
    uint32_t sector = tableSector + static_cast<uint32_t>(offset / SECTOR_BYTES);
    if (sector != cachedSector) {
        tableCache.resize(SECTOR_BYTES);
        if (!reader(context, sector, 1, tableCache.data())) {
            cachedSector = UINT32_MAX;
            return 0;
        }
        cachedSector = sector;
    }
    size_t within = offset % SECTOR_BYTES;
    if (wideTable) {
        uint32_t next;
        memcpy(&next, tableCache.data() + within, sizeof(next));
        return next;
    }
    uint16_t next;
    memcpy(&next, tableCache.data() + within, sizeof(next));
    // The 16-bit end and reserved values stand for the 32-bit ones.
    return next >= 0xFFF0 ? 0xFFFF0000u | next : next;
}

bool FATXVolume::ReadClusters(uint32_t cluster, uint32_t count, void *buffer)
{
    uint32_t first = dataSector + (cluster - 1) * sectorsPerCluster;
    return reader(context, first, count * sectorsPerCluster, buffer);
}

// --- Folders

bool FATXVolume::ReadDirectory(uint32_t firstCluster, std::vector<Entry> *entries)
{
    entries->clear();
    std::vector<uint8_t> cluster(static_cast<size_t>(sectorsPerCluster) * SECTOR_BYTES);
    uint32_t current = firstCluster;
    for (uint32_t followed = 0; IsDataCluster(current) && followed < MAX_FOLDER_CLUSTERS; followed++) {
        if (!ReadClusters(current, 1, cluster.data()))
            return false;
        for (size_t offset = 0; offset + sizeof(FATXDirectoryEntry) <= cluster.size(); offset += sizeof(FATXDirectoryEntry)) {
            FATXDirectoryEntry stored;
            memcpy(&stored, cluster.data() + offset, sizeof(stored));
            if (stored.nameLength == END_OF_FOLDER || stored.nameLength == END_OF_FOLDER_ERASED)
                return true;
            if (stored.nameLength == DELETED_ENTRY)
                continue;
            if (stored.nameLength > MAX_NAME_LENGTH || !IsValidName(stored.name, stored.nameLength)) {
                Describe("folder cluster %lu (sector %lu) entry %u is not a FATX entry (name length %u); %lu sectors a cluster, table at sector %lu, "
                         "data at sector %lu, %lu clusters", static_cast<unsigned long>(current),
                         static_cast<unsigned long>(dataSector + (current - 1) * sectorsPerCluster), static_cast<unsigned>(offset / sizeof(FATXDirectoryEntry)),
                         static_cast<unsigned>(stored.nameLength), static_cast<unsigned long>(sectorsPerCluster), static_cast<unsigned long>(tableSector),
                         static_cast<unsigned long>(dataSector), static_cast<unsigned long>(clusterCount));
                return false;
            }
            Entry entry;
            entry.entry.name.assign(stored.name, stored.nameLength);
            entry.entry.isDirectory = (stored.attributes & ATTRIBUTE_DIRECTORY) != 0;
            entry.entry.size = entry.entry.isDirectory ? 0 : stored.size;
            entry.entry.isReadOnly = (stored.attributes & ATTRIBUTE_READ_ONLY) != 0;
            entry.entry.isHidden = (stored.attributes & ATTRIBUTE_HIDDEN) != 0;
            entry.entry.lastWriteTime = SecondsOf(stored.modifiedDate, stored.modifiedTime);
            entry.firstCluster = stored.firstCluster;
            entries->push_back(std::move(entry));
        }
        current = NextCluster(current);
    }
    return true;
}

bool FATXVolume::Find(const char *path, Entry *found, storage::ListResult *failure)
{
    found->entry = storage::DirectoryEntry{};
    found->entry.isDirectory = true;
    found->firstCluster = rootCluster;
    size_t position = 0;
    std::vector<Entry> entries;
    for (std::string_view part = NextPart(path, &position); !part.empty(); part = NextPart(path, &position)) {
        if (!found->entry.isDirectory) {
            *failure = storage::ListResult::NOT_FOUND;
            return false;
        }
        if (!ReadDirectory(found->firstCluster, &entries)) {
            *failure = storage::ListResult::FAILED;
            return false;
        }
        bool matched = false;
        for (Entry &entry : entries) {
            if (entry.entry.name.size() == part.size() && strncasecmp(entry.entry.name.c_str(), part.data(), part.size()) == 0) {
                *found = std::move(entry);
                matched = true;
                break;
            }
        }
        if (!matched) {
            *failure = storage::ListResult::NOT_FOUND;
            return false;
        }
    }
    return true;
}

storage::ListResult FATXVolume::ListDirectory(const char *path, std::vector<storage::DirectoryEntry> *entries)
{
    entries->clear();
    Entry folder;
    storage::ListResult failure = storage::ListResult::FAILED;
    if (!Find(path, &folder, &failure))
        return failure;
    if (!folder.entry.isDirectory)
        return storage::ListResult::NOT_A_FOLDER;
    std::vector<Entry> found;
    if (!ReadDirectory(folder.firstCluster, &found))
        return storage::ListResult::FAILED;
    for (Entry &entry : found)
        entries->push_back(std::move(entry.entry));
    return storage::ListResult::SUCCESS;
}

// --- Files

ReadFileResult FATXVolume::ReadFile(const char *path, size_t maxBytes, std::vector<uint8_t> *contents)
{
    contents->clear();
    Entry file;
    storage::ListResult failure = storage::ListResult::FAILED;
    if (!Find(path, &file, &failure))
        return failure == storage::ListResult::NOT_FOUND ? ReadFileResult::NOT_FOUND : ReadFileResult::FAILED;
    if (file.entry.isDirectory)
        return ReadFileResult::IS_A_FOLDER;
    if (file.entry.size > maxBytes)
        return ReadFileResult::TOO_LARGE;
    size_t clusterBytes = static_cast<size_t>(sectorsPerCluster) * SECTOR_BYTES;
    size_t clusters = (file.entry.size + clusterBytes - 1) / clusterBytes;
    std::vector<uint8_t> data(clusters * clusterBytes);
    uint32_t current = file.firstCluster;
    size_t done = 0;
    while (done < clusters) {
        if (!IsDataCluster(current))
            return ReadFileResult::FAILED;
        // Clusters that follow each other on the volume are read in one go.
        uint32_t run = 1;
        uint32_t next = NextCluster(current);
        while (done + run < clusters && next == current + run) {
            run++;
            next = NextCluster(current + run - 1);
        }
        if (!ReadClusters(current, run, data.data() + done * clusterBytes))
            return ReadFileResult::FAILED;
        done += run;
        current = next;
    }
    data.resize(file.entry.size);
    *contents = std::move(data);
    return ReadFileResult::SUCCESS;
}

}  // namespace xodk::console::memory_units
