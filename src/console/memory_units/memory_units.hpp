// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Memory units: the cards in a controller's slots, and other USB mass-storage devices the console sees on its ports.
// A title starts the USB host (<xodk/input/usb.hpp>), calls Start, and walks the hubs (usb::PollHubs) as it does for
// pads; units then come and go with the walks. A unit's sectors are read and written directly, and its FATX volume
// (as the dashboard formats a memory unit) is listed and read here; this API does not write files. The C API is
// <xodk/console/memory_units.h>.
//
//     xodk::input::usb::Start();
//     xodk::console::memory_units::Start();
//     ... each frame: xodk::input::usb::PollHubs();
//     for (const auto &unit : xodk::console::memory_units::ListMemoryUnits())
//         ... unit.port, unit.slot, ListDirectory(unit.id, "\\", &entries), ReadFile(unit.id, "\\file.bin", ...)

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include <xodk/console/storage.hpp>

namespace xodk::console::memory_units {

// The size of a unit's sectors: memory units have 512-byte sectors, and units with other sizes are not taken.
inline constexpr uint32_t SECTOR_BYTES = 512;

// The units kept at once; more are not taken until one goes.
inline constexpr size_t MAX_UNITS = 8;

// A connected unit.
struct MemoryUnit {
    uint32_t id;           // names the unit in the calls below while it stays connected; a unit plugged in again gets a new one
    int port;              // the controller port on the front (1 to 4), 0 when it cannot be told
    char slot;             // 'A' or 'B' for a controller's slots, 0 for a unit on another hub port
    uint32_t sectorCount;  // the unit's size in SECTOR_BYTES sectors
    uint16_t vendorId;     // USB vendor and product
    uint16_t productId;
};

enum class AccessResult : uint32_t {
    SUCCESS = 0,
    NOT_CONNECTED = 1,  // no unit with this id (it was pulled out)
    OUT_OF_RANGE = 2,   // past the unit's last sector
    DEVICE_ERROR = 3,   // the unit reported an error, or the transfer failed
    TIMED_OUT = 4,      // the unit did not answer in time
    OUT_OF_MEMORY = 5,  // no USB transfer memory
    READ_ONLY = 6,      // the unit's FATX layout was found by search (IsReadOnly), so it is not written
};

[[nodiscard]] const char *DescribeAccessResult(AccessResult result);

enum class ReadFileResult : uint32_t {
    SUCCESS = 0,
    NOT_FOUND = 1,     // no such file, or a folder on its path is missing
    IS_A_FOLDER = 2,   // the path names a folder
    TOO_LARGE = 3,     // the file is bigger than allowed
    NOT_FATX = 4,      // the unit has no FATX volume
    FAILED = 5,        // the unit could not be read
};

[[nodiscard]] const char *DescribeReadFileResult(ReadFileResult result);

// Registers the memory unit driver with the USB host. Call after input::usb::Start and before the hubs are first walked:
// a unit found by a walk before Start is not seen until it is plugged in again. Again after usb::Stop and usb::Start.
void Start();

// The units connected now, in the order they came.
[[nodiscard]] std::vector<MemoryUnit> ListMemoryUnits();

// Reads sectorCount sectors from firstSector into buffer (sectorCount * SECTOR_BYTES bytes). Waits for the unit, up to a
// few seconds; call from the title's thread, never from a callback of the USB host.
[[nodiscard]] AccessResult ReadSectors(uint32_t unitId, uint32_t firstSector, uint32_t sectorCount, void *buffer);

// Writes sectorCount sectors from buffer at firstSector, as ReadSectors reads them. READ_ONLY when IsReadOnly(unitId).
[[nodiscard]] AccessResult WriteSectors(uint32_t unitId, uint32_t firstSector, uint32_t sectorCount, const void *buffer);

// The entries of the folder at path on the unit's FATX volume ("\" for its top, "\Saves"; "/" also separates), as
// storage::ListDirectory gives them. NOT_FOUND also when the unit is gone; FAILED when it has no FATX volume or could
// not be read.
[[nodiscard]] storage::ListResult ListDirectory(uint32_t unitId, const char *path, std::vector<storage::DirectoryEntry> *entries);

// The whole file at path on the unit's FATX volume, if it is at most maxBytes. contents is replaced; on failure it is
// left empty.
[[nodiscard]] ReadFileResult ReadFile(uint32_t unitId, const char *path, size_t maxBytes, std::vector<uint8_t> *contents);

// What made the last ListDirectory or ReadFile fail, for a log or a screen: the unit's answer to the command that failed
// ("command 28 at sector 16: data 0 of 16384 bytes, status valid 1 residue 16384") or what was wrong with the volume.
// Empty when the last call succeeded or failed for no such reason.
[[nodiscard]] const char *LastFailure();

// Anything unusual the last ListDirectory or ReadFile found on the unit, for a log or a screen: a FATX volume laid out
// otherwise than the console's formatter does it ("FATX layout found by search, read only: ..."), or folder slots that
// hold no FATX entry, which are skipped ("3 folder slots hold no FATX entry ..."). Empty when nothing was.
[[nodiscard]] const char *LastNote();

// Whether the unit's FATX layout was found by search when its volume was last opened (by ListDirectory or ReadFile):
// another formatter's layout, whose table and cluster size are inferred. Such a unit is only read; WriteSectors gives
// READ_ONLY. False for a unit not opened yet or not connected.
[[nodiscard]] bool IsReadOnly(uint32_t unitId);

}  // namespace xodk::console::memory_units
