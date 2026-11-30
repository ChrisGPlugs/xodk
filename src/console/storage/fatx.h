// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The on-disk layout of a FATX volume as far as formatting needs it: the superblock at its start, then the cluster table
// (16-bit entries below 65520 clusters, 32-bit above), then the root directory's cluster. See
// https://xboxdevwiki.net/FATX.

#pragma once

#include <cstddef>
#include <cstdint>

namespace xodk::console::storage {

// "FATX" as the superblock stores it, little-endian.
inline constexpr uint32_t FATX_SIGNATURE = 0x58544146;

// The first cluster count that needs 32-bit cluster table entries.
inline constexpr uint32_t FATX32_FIRST_CLUSTER_COUNT = 65520;

struct [[gnu::packed]] FatxSuperblock {
    uint32_t signature;
    uint32_t volumeId;
    uint32_t sectorsPerCluster;
    uint32_t rootDirectoryCluster;
    uint16_t unused;
};

static_assert(sizeof(FatxSuperblock) == 18);
static_assert(offsetof(FatxSuperblock, sectorsPerCluster) == 8);
static_assert(offsetof(FatxSuperblock, rootDirectoryCluster) == 12);

}  // namespace xodk::console::storage
