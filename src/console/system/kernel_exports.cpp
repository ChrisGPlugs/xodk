// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The running kernel's exports by ordinal, from the export directory of its image, which every kernel keeps mapped at
// 0x80010000 as a PE image (Microsoft's PE/COFF specification: the export directory is the optional header's first data
// directory; its address table is indexed by ordinal minus the ordinal base).

#include <xodk/console/system.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::console::system {

namespace {

constexpr uintptr_t KERNEL_IMAGE_BASE = 0x80010000;
constexpr uint16_t DOS_SIGNATURE = 0x5A4D;           // "MZ"
constexpr uint32_t PE_HEADER_OFFSET_FIELD = 0x3C;     // where the DOS header keeps the PE header's offset
constexpr uint32_t EXPORT_DIRECTORY_FIELD = 24 + 96;  // the PE signature and file header (24 bytes), then 96 into the optional header

// The export directory's fields used here.
struct ExportDirectory {
    uint32_t characteristics;
    uint32_t timeDateStamp;
    uint16_t majorVersion;
    uint16_t minorVersion;
    uint32_t nameAddress;
    uint32_t ordinalBase;
    uint32_t addressCount;
    uint32_t nameCount;
    uint32_t addressTable;  // relative to the image base, like every address in the directory
};
static_assert(sizeof(ExportDirectory) == 32);

template <typename Value>
Value ReadImage(uint32_t offset)
{
    return *reinterpret_cast<const Value *>(KERNEL_IMAGE_BASE + offset);
}

}  // namespace

void *FindKernelExport(uint32_t ordinal)
{
    if (!MmIsAddressValid(reinterpret_cast<PVOID>(KERNEL_IMAGE_BASE)) || ReadImage<uint16_t>(0) != DOS_SIGNATURE)
        return nullptr;
    uint32_t peHeader = ReadImage<uint32_t>(PE_HEADER_OFFSET_FIELD);
    uint32_t directoryOffset = ReadImage<uint32_t>(peHeader + EXPORT_DIRECTORY_FIELD);
    if (directoryOffset == 0)
        return nullptr;
    ExportDirectory directory = ReadImage<ExportDirectory>(directoryOffset);
    if (ordinal < directory.ordinalBase || ordinal - directory.ordinalBase >= directory.addressCount)
        return nullptr;
    uint32_t address = ReadImage<uint32_t>(directory.addressTable + 4 * (ordinal - directory.ordinalBase));
    if (address == 0)
        return nullptr;
    return reinterpret_cast<void *>(KERNEL_IMAGE_BASE + address);
}

}  // namespace xodk::console::system
