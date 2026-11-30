// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Luke Usher
// SPDX-FileCopyrightText: 2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The hard disk's config sectors (sectors 8 and up of partition 0): each holds a header, 492 bytes of data, a
// checksum and a footer. Sector 0 of them is the network settings, which also carry an HMAC over their contents.

#include <cstring>
#include <xodk/network/settings.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::network {

namespace {

constexpr uint32_t SECTOR_BYTES = 512;
constexpr uint32_t FIRST_CONFIG_SECTOR = 8;
constexpr uint32_t NETWORK_CONFIG_SECTOR = 0;
constexpr uint32_t CONFIG_SECTOR_HEADER = 0x79132568;
constexpr uint32_t CONFIG_SECTOR_FOOTER = 0xAA550000;
constexpr uint32_t CONFIG_DATA_BYTES = 492;
// "XBV2" and "XBCP" as the settings store them.
constexpr uint32_t SETTINGS_HEADER_V2 = 0x58425632;
constexpr uint32_t SETTINGS_FOOTER = 0x58424350;
// The HMAC covers the settings from headerV2 on.
constexpr uint32_t SIGNED_BYTES = 0x1B0;

struct [[gnu::packed]] ConfigSector {
    uint32_t header;
    uint32_t version1;  // 1
    uint32_t version2;  // 1
    uint8_t data[CONFIG_DATA_BYTES];
    uint32_t checksum;
    uint32_t footer;
};

static_assert(sizeof(ConfigSector) == SECTOR_BYTES);
static_assert(sizeof(NetworkSettings) == CONFIG_DATA_BYTES);

// The ones' complement sum of the sector's words with end-around carry, as the dashboard computes it; stored inverted.
uint32_t Checksum(const ConfigSector &sector)
{
    uint32_t words[SECTOR_BYTES / 4];
    memcpy(words, &sector, sizeof(words));
    uint32_t sum = 0;
    uint32_t carry = 0;
    for (uint32_t word : words) {
        if (word > word + sum)
            carry++;
        sum += word;
    }
    return (carry > carry + sum ? 1 : 0) + carry + sum;
}

// Partition 0, the raw config area, open for reading and writing; null when it cannot be opened.
HANDLE OpenConfigPartition()
{
    ANSI_STRING name;
    RtlInitAnsiString(&name, "\\Device\\Harddisk0\\partition0");
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    HANDLE partition;
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = NtOpenFile(&partition, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &ioStatus, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 FILE_SYNCHRONOUS_IO_ALERT);
    return NT_SUCCESS(status) ? partition : nullptr;
}

LARGE_INTEGER OffsetOfSector(uint32_t index)
{
    LARGE_INTEGER offset;
    offset.QuadPart = static_cast<LONGLONG>(FIRST_CONFIG_SECTOR + index) * SECTOR_BYTES;
    return offset;
}

// Reads config sector index's data; false when it cannot be read or is not a valid sector.
bool ReadConfigSector(HANDLE partition, uint32_t index, void *data)
{
    ConfigSector sector;
    LARGE_INTEGER offset = OffsetOfSector(index);
    IO_STATUS_BLOCK ioStatus;
    if (!NT_SUCCESS(NtReadFile(partition, nullptr, nullptr, nullptr, &ioStatus, &sector, SECTOR_BYTES, &offset)))
        return false;
    if (sector.header != CONFIG_SECTOR_HEADER || sector.footer != CONFIG_SECTOR_FOOTER || sector.version1 != 1 || sector.version2 != 1)
        return false;
    uint32_t stored = sector.checksum;
    sector.checksum = 0;
    if (stored != ~Checksum(sector))
        return false;
    memcpy(data, sector.data, CONFIG_DATA_BYTES);
    return true;
}

bool WriteConfigSector(HANDLE partition, uint32_t index, const void *data)
{
    ConfigSector sector;
    sector.header = CONFIG_SECTOR_HEADER;
    sector.footer = CONFIG_SECTOR_FOOTER;
    sector.version1 = 1;
    sector.version2 = 1;
    sector.checksum = 0;
    memcpy(sector.data, data, CONFIG_DATA_BYTES);
    sector.checksum = ~Checksum(sector);
    LARGE_INTEGER offset = OffsetOfSector(index);
    IO_STATUS_BLOCK ioStatus;
    return NT_SUCCESS(NtWriteFile(partition, nullptr, nullptr, nullptr, &ioStatus, &sector, SECTOR_BYTES, &offset));
}

}  // namespace

bool LoadNetworkSettings(NetworkSettings *settings)
{
    HANDLE partition = OpenConfigPartition();
    if (partition == nullptr)
        return false;
    bool read = ReadConfigSector(partition, NETWORK_CONFIG_SECTOR, settings);
    NtClose(partition);
    if (!read || settings->footer != SETTINGS_FOOTER) {
        memset(settings, 0, sizeof(*settings));
        settings->footer = SETTINGS_FOOTER;
    }
    return true;
}

bool SaveNetworkSettings(const NetworkSettings &settings)
{
    HANDLE partition = OpenConfigPartition();
    if (partition == nullptr)
        return false;
    NetworkSettings signedSettings = settings;
    signedSettings.headerV2 = SETTINGS_HEADER_V2;
    signedSettings.footer = SETTINGS_FOOTER;
    auto *signedPart = reinterpret_cast<PUCHAR>(&signedSettings.headerV2);
    XcHMAC(XboxHDKey, XBOX_KEY_LENGTH, signedPart, SIGNED_BYTES, signedPart, 4, signedSettings.hmac);
    bool written = WriteConfigSector(partition, NETWORK_CONFIG_SECTOR, &signedSettings);
    NtClose(partition);
    return written;
}

}  // namespace xodk::network
