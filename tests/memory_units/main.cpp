// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The memory unit API (src/console/memory_units) against a unit made by tests/memory_units/make_unit_image.py: the
// unit is found and its size read, its FATX volume's folders list and a 1 MB file in scattered clusters reads back
// byte for byte, sectors written at the end of the unit read back and are put back as they were, and reads past the
// end, of missing files and above a size limit are refused. Prints "memory_units: PASS/FAIL ..." per check and
// "memory_units: done, N passed, M failed".

#include "test_status.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include <xodk/console/memory_units.hpp>
#include <xodk/input/usb.hpp>

using namespace xodk;
using namespace xodk::console;
namespace status = tests::status;

namespace {

// What make_unit_image.py puts on the unit: an 8 MB unit, and a 1 MB file of its byte pattern.
constexpr uint32_t UNIT_SECTORS = 8 * 1024 * 1024 / memory_units::SECTOR_BYTES;
constexpr size_t BIOS_BYTES = 1024 * 1024;
constexpr std::chrono::seconds WAIT_FOR_UNIT{20};

int passed = 0;
int failed = 0;

void Check(bool condition, const char *what, const std::string &detail = "")
{
    if (condition)
        passed++;
    else
        failed++;
    status::Report(condition ? status::Verdict::PASS : status::Verdict::FAIL, "memory_units: %s %s (%s)\n", condition ? "PASS" : "FAIL", what,
                   detail.c_str());
}

// The pattern make_unit_image.py fills the test file with.
uint8_t PatternByte(size_t index)
{
    return static_cast<uint8_t>(index * 7 + 3 + (index >> 12));
}

std::string Names(const std::vector<storage::DirectoryEntry> &entries)
{
    std::string names;
    for (const storage::DirectoryEntry &entry : entries)
        names += (names.empty() ? "" : ",") + entry.name + (entry.isDirectory ? "/" : "");
    return names;
}

void CheckUnit(memory_units::MemoryUnit unit)
{
    char detail[96];
    // The list sends the unit nothing; its size is asked here.
    memory_units::AccessResult capacity = memory_units::ReadCapacity(unit.id, &unit.sectorCount);
    Check(capacity == memory_units::AccessResult::SUCCESS, "the unit's size is read", memory_units::DescribeAccessResult(capacity));
    std::snprintf(detail, sizeof(detail), "port %d slot %c, %lu sectors, %04x:%04x", unit.port, unit.slot ? unit.slot : '-',
                  static_cast<unsigned long>(unit.sectorCount), unit.vendorId, unit.productId);
    Check(unit.sectorCount == UNIT_SECTORS && unit.port >= 1, "the unit and its size", detail);

    std::vector<storage::DirectoryEntry> entries;
    storage::ListResult listed = memory_units::ListDirectory(unit.id, "\\", &entries);
    Check(listed == storage::ListResult::SUCCESS && Names(entries) == "OMOS/,readme.txt", "the top folder", Names(entries));
    listed = memory_units::ListDirectory(unit.id, "\\OMOS\\BIOS", &entries);
    bool sized = entries.size() == 1 && entries[0].size == BIOS_BYTES;
    Check(listed == storage::ListResult::SUCCESS && Names(entries) == "test 1m.bin" && sized, "a nested folder", Names(entries));

    std::vector<uint8_t> contents;
    auto start = std::chrono::steady_clock::now();
    memory_units::ReadFileResult read = memory_units::ReadFile(unit.id, "\\omos\\bios\\TEST 1M.BIN", BIOS_BYTES, &contents);
    auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    size_t wrong = contents.size() == BIOS_BYTES ? 0 : 1;
    for (size_t index = 0; index < contents.size() && wrong == 0; index++) {
        if (contents[index] != PatternByte(index))
            wrong = index + 1;
    }
    std::snprintf(detail, sizeof(detail), "%s, %zu bytes in %lu ms", memory_units::DescribeReadFileResult(read), contents.size(),
                  static_cast<unsigned long>(took));
    Check(read == memory_units::ReadFileResult::SUCCESS && wrong == 0, "a 1 MB file in scattered clusters reads back", detail);
    size_t fileSize = 0;
    read = memory_units::ReadFile(unit.id, "\\OMOS\\BIOS\\test 1m.bin", BIOS_BYTES - 1, &contents, &fileSize);
    Check(read == memory_units::ReadFileResult::TOO_LARGE && fileSize == BIOS_BYTES, "a file above the limit gives its size",
          std::string(memory_units::DescribeReadFileResult(read)) + ", " + std::to_string(fileSize) + " bytes");
    read = memory_units::ReadFile(unit.id, "\\OMOS\\missing.bin", BIOS_BYTES, &contents);
    Check(read == memory_units::ReadFileResult::NOT_FOUND, "a missing file", memory_units::DescribeReadFileResult(read));

    // The last 40 sectors (more than one command's 32): written, read back, then put back.
    constexpr uint32_t COUNT = 40;
    uint32_t first = unit.sectorCount - COUNT;
    std::vector<uint8_t> original(COUNT * memory_units::SECTOR_BYTES);
    std::vector<uint8_t> written(original.size());
    std::vector<uint8_t> back(original.size());
    for (size_t index = 0; index < written.size(); index++)
        written[index] = static_cast<uint8_t>(index ^ 0x5A);
    memory_units::AccessResult result = memory_units::ReadSectors(unit.id, first, COUNT, original.data());
    Check(result == memory_units::AccessResult::SUCCESS, "reading the last sectors", memory_units::DescribeAccessResult(result));
    Check(!memory_units::IsLayoutFoundBySearch(unit.id), "a unit in the console's layout is not found by search");
    result = memory_units::WriteSectors(unit.id, first, COUNT, written.data());
    Check(result == memory_units::AccessResult::SUCCESS, "writing them", memory_units::DescribeAccessResult(result));
    result = memory_units::ReadSectors(unit.id, first, COUNT, back.data());
    Check(result == memory_units::AccessResult::SUCCESS && back == written, "they read back as written", memory_units::DescribeAccessResult(result));
    result = memory_units::WriteSectors(unit.id, first, COUNT, original.data());
    Check(result == memory_units::AccessResult::SUCCESS, "putting them back", memory_units::DescribeAccessResult(result));
    result = memory_units::ReadSectors(unit.id, unit.sectorCount - 1, 2, back.data());
    Check(result == memory_units::AccessResult::OUT_OF_RANGE, "a read past the end", memory_units::DescribeAccessResult(result));
}

}  // namespace

int main(int, char **)
{
    status::Start("memory_units", 2);
    status::Begin("waiting for a memory unit");
    input::usb::Start();
    memory_units::Start();
    std::printf("memory_units: ready\n");
    std::vector<memory_units::MemoryUnit> units;
    auto start = std::chrono::steady_clock::now();
    auto slowestList = std::chrono::steady_clock::duration::zero();
    while (units.empty() && std::chrono::steady_clock::now() - start < WAIT_FOR_UNIT) {
        input::usb::PollHubs();
        auto listStart = std::chrono::steady_clock::now();
        units = memory_units::ListMemoryUnits();
        slowestList = std::max(slowestList, std::chrono::steady_clock::now() - listStart);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    Check(units.size() == 1, "one memory unit found", std::to_string(units.size()) + " unit(s)");
    auto slowestMs = std::chrono::duration_cast<std::chrono::milliseconds>(slowestList).count();
    Check(slowestMs < 5, "listing the units never waits", "slowest list " + std::to_string(slowestMs) + " ms");
    if (units.size() == 1) {
        status::Begin("reading and writing it");
        CheckUnit(units[0]);
    }
    std::printf("memory_units: done, %d passed, %d failed\n", passed, failed);
    status::Finish();
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
