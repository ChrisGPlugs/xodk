// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: Dominic Szablewski (https://phoboslab.org)
// SPDX-FileCopyrightText: 2026 XODK contributors

// MPEG video's tables: MPEG-1's (ISO/IEC 11172-2 Annex B and §2.4.4), which MPEG-2 shares, and the ones MPEG-2 adds
// (ISO/IEC 13818-2 Annex B and §7.3): the variable-length codes as lookup tables, the zig-zag and alternate scans, the
// default quantiser matrices, MPEG-2's quantiser scales, and the factors the MPEG-1 inverse transform's coefficients are
// scaled by first. The MPEG-1 code trees the lookup tables are built from (video_code_tables.cpp, when the program is
// compiled) are pl_mpeg's (MIT, LICENSES/MIT.txt; its author above), so the decoder reads every code exactly as pl_mpeg
// does, invalid codes included; MPEG-2's own tables are built from the standard's lists of codes.
//
// A lookup reads the next 32 bits: their top bits index a primary table, whose entry is the code (its value and length)
// or, for a longer code, the place of a secondary table that the bits after them index.

#pragma once

#include "media/video/video_bit_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace xodk::media::video {

// --- Lookup tables

// A table entry: a code's value and length in bits; with length 0, the code goes on in the secondary table from entry
// value, indexed by the next run bits. Laid out as the 32-bit word ReadCode loads (little-endian: value, run, length).
struct CodeEntry {
    int16_t value;
    uint8_t run;     // DCT coefficients: how many zero coefficients come before this one (or one of the RUN_ markers)
    uint8_t length;
};

template <uint32_t PrimaryBits, size_t SecondaryEntries>
struct CodeTable {
    static constexpr uint32_t PRIMARY_BITS = PrimaryBits;
    std::array<CodeEntry, size_t{1} << PrimaryBits> primary;
    std::array<CodeEntry, SecondaryEntries> secondary;
};

// Reads the next code of table and moves past it. Each entry is loaded as one 32-bit word and taken apart with shifts:
// loaded a byte at a time into a register's parts (AL, AH), as compilers do with the structure, the Pentium III stalls.
template <typename Table>
inline CodeEntry ReadCode(BitReader &reader, const Table &table)
{
    static_assert(sizeof(CodeEntry) == sizeof(uint32_t));
    const uint32_t word = reader.PeekWord();
    uint32_t packed;
    std::memcpy(&packed, &table.primary[word >> (32 - Table::PRIMARY_BITS)], sizeof(packed));
    if ((packed >> 24) == 0) {
        const uint32_t index = (packed & 0xFFFF) + ((word << Table::PRIMARY_BITS) >> (32 - ((packed >> 16) & 0xFF)));
        std::memcpy(&packed, &table.secondary[index], sizeof(packed));
    }
    reader.Skip(packed >> 24);
    return CodeEntry{static_cast<int16_t>(packed & 0xFFFF), static_cast<uint8_t>((packed >> 16) & 0xFF), static_cast<uint8_t>(packed >> 24)};
}

// The DCT coefficient tables' run markers: the end of the block, an escape (a 6-bit run and an 8- or 16-bit level
// follow in MPEG-1, a 6-bit run and a 12-bit level in MPEG-2), and a code that is not in the table. Each is at least
// 64, so a run that reaches past the block's last coefficient and these take the same branch.
inline constexpr uint8_t RUN_END_OF_BLOCK = 64;
inline constexpr uint8_t RUN_ESCAPE = 65;
inline constexpr uint8_t RUN_INVALID = 66;

// Macroblock address increment (Table B.1): 1 to 33, 34 for stuffing, 35 for an escape (33 more).
inline constexpr int MACROBLOCK_STUFFING = 34;
inline constexpr int MACROBLOCK_ESCAPE = 35;

// Macroblock type bits (Tables B.2a to B.2c).
inline constexpr int MACROBLOCK_INTRA = 0x01;
inline constexpr int MACROBLOCK_PATTERN = 0x02;
inline constexpr int MACROBLOCK_MOTION_BACKWARD = 0x04;
inline constexpr int MACROBLOCK_MOTION_FORWARD = 0x08;
inline constexpr int MACROBLOCK_QUANTISER = 0x10;

// The tables (their sizes are what video_code_tables.cpp's builder works out).
extern const CodeTable<7, 54> MACROBLOCK_ADDRESS_INCREMENT_TABLE;
extern const CodeTable<2, 1> MACROBLOCK_TYPE_INTRA_TABLE;
extern const CodeTable<6, 1> MACROBLOCK_TYPE_PREDICTIVE_TABLE;
extern const CodeTable<6, 1> MACROBLOCK_TYPE_BIDIRECTIONAL_TABLE;
extern const CodeTable<7, 36> CODED_BLOCK_PATTERN_TABLE;
extern const CodeTable<7, 38> MOTION_CODE_TABLE;
extern const CodeTable<7, 1> DC_SIZE_LUMINANCE_TABLE;
extern const CodeTable<8, 1> DC_SIZE_CHROMINANCE_TABLE;
// Table B.5c/d with each code's sign bit: for the first coefficient of a non-intra block ('1s' is run 0, level 1) and
// for every other coefficient ('10' ends the block, '11s' is run 0, level 1).
extern const CodeTable<10, 240> FIRST_COEFFICIENT_TABLE;
extern const CodeTable<10, 240> NEXT_COEFFICIENT_TABLE;

// MPEG-2's (13818-2 Annex B): the DC sizes up to 11 (Tables B-12 and B-13), and Table B-15 with each code's sign bit,
// for the coefficients of intra blocks when intra_vlc_format is 1 ('0110' ends the block). Its other blocks use the
// tables above (Table B-14 is MPEG-1's Table B.5c/d).
extern const CodeTable<9, 1> DC_SIZE_LUMINANCE_MPEG2_TABLE;
extern const CodeTable<10, 1> DC_SIZE_CHROMINANCE_MPEG2_TABLE;
extern const CodeTable<10, 228> INTRA_COEFFICIENT_TABLE_ONE;

// MPEG-2's codes as the standard lists them, for the tests that check the tables against them: each code's bits as
// text (a sign bit follows a coefficient's), its value (a coefficient's level) and run (or a marker).
struct CodeText {
    const char *bits;
    int16_t value;
    uint8_t run;
};

extern const CodeText DC_SIZE_LUMINANCE_MPEG2_CODES[12];
extern const CodeText DC_SIZE_CHROMINANCE_MPEG2_CODES[12];
extern const CodeText INTRA_COEFFICIENT_ONE_CODES[113];

// --- The codes as pl_mpeg's trees, for the tests that check the tables against them

// One branch of a node: the node it leads to (an even index), or 0 and the code's value, or -1 for no code.
struct CodeTreeEntry {
    int16_t next;
    int16_t value;
};

// Walks tree from the top bit of bits as pl_mpeg reads a code; the value (0 for no code) and the bits it took.
CodeEntry WalkCodeTree(const CodeTreeEntry *tree, uint32_t bits);

extern const CodeTreeEntry MACROBLOCK_ADDRESS_INCREMENT_TREE[];
extern const CodeTreeEntry MACROBLOCK_TYPE_INTRA_TREE[];
extern const CodeTreeEntry MACROBLOCK_TYPE_PREDICTIVE_TREE[];
extern const CodeTreeEntry MACROBLOCK_TYPE_BIDIRECTIONAL_TREE[];
extern const CodeTreeEntry CODED_BLOCK_PATTERN_TREE[];
extern const CodeTreeEntry MOTION_CODE_TREE[];
extern const CodeTreeEntry DC_SIZE_LUMINANCE_TREE[];
extern const CodeTreeEntry DC_SIZE_CHROMINANCE_TREE[];
// Values are run << 8 | level, 0x0001 for '1' (whose next bit decides it) and -1 (0xFFFF) for an escape.
extern const CodeTreeEntry COEFFICIENT_TREE[];

// --- Scan order and matrices

// The zig-zag scan (Figure D.30): the coefficient (row * 8 + column) at each position of the scan.
extern const std::array<uint8_t, 64> ZIG_ZAG;

// MPEG-2's alternate scan (13818-2 Figure 7-2, alternate_scan 1), for interlaced pictures: the same.
extern const std::array<uint8_t, 64> ALTERNATE_SCAN;

// MPEG-2's quantiser_scale for each quantiser_scale_code (13818-2 Table 7-6): linear (q_scale_type 0) and non-linear
// (q_scale_type 1). Code 0 is forbidden.
extern const std::array<std::array<uint8_t, 32>, 2> QUANTISER_SCALES;

// The default quantiser matrices (§2.4.4.2), in row order.
extern const std::array<uint8_t, 64> DEFAULT_INTRA_MATRIX;
extern const std::array<uint8_t, 64> DEFAULT_NON_INTRA_MATRIX;

// The factors each dequantised MPEG-1 coefficient is multiplied by before pl_mpeg's inverse transform (the scaled
// transform's factors, in 1/32), in row order.
extern const std::array<uint8_t, 64> PREMULTIPLIER;

}  // namespace xodk::media::video
