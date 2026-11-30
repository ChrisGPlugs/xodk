// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: Dominic Szablewski (https://phoboslab.org)
// SPDX-FileCopyrightText: 2026 XODK contributors

// MPEG video's tables (video_code_tables.h). The MPEG-1 code trees and the matrices are pl_mpeg's (third_party/pl_mpeg,
// pl_mpeg.h), kept under its MIT licence (LICENSES/MIT.txt) with its author's copyright above; MPEG-2's codes, its
// alternate scan and its quantiser scales are ISO/IEC 13818-2's (Annex B, Figure 7-2, Table 7-6).
//
// The lookup tables are built from the trees and the lists when this file is compiled: every leaf of a tree is a code
// (its bits and length); a code no longer than the primary table's index fills the entries its bits begin, a longer one
// fills a secondary table that the primary entry of its first bits points to. A tree's "no code" branch is a code with
// value 0, as pl_mpeg reads it; bits that begin no code of a list read as an invalid code (RUN_INVALID).

#include "media/video/video_code_tables.h"

#include <algorithm>

namespace xodk::media::video {

// --- The trees (pl_mpeg's: each node is two entries, for a 0 bit and a 1 bit; the comment is the bits that lead to it)

constexpr CodeTreeEntry MACROBLOCK_ADDRESS_INCREMENT_TREE[] = {
    {1 * 2, 0}, {0, 1},  // 0: x
    {2 * 2, 0}, {3 * 2, 0},  // 1: 0x
    {4 * 2, 0}, {5 * 2, 0},  // 2: 00x
    {0, 3}, {0, 2},  // 3: 01x
    {6 * 2, 0}, {7 * 2, 0},  // 4: 000x
    {0, 5}, {0, 4},  // 5: 001x
    {8 * 2, 0}, {9 * 2, 0},  // 6: 0000x
    {0, 7}, {0, 6},  // 7: 0001x
    {10 * 2, 0}, {11 * 2, 0},  // 8: 0000 0x
    {12 * 2, 0}, {13 * 2, 0},  // 9: 0000 1x
    {14 * 2, 0}, {15 * 2, 0},  // 10: 0000 00x
    {16 * 2, 0}, {17 * 2, 0},  // 11: 0000 01x
    {18 * 2, 0}, {19 * 2, 0},  // 12: 0000 10x
    {0, 9}, {0, 8},  // 13: 0000 11x
    {-1, 0}, {20 * 2, 0},  // 14: 0000 000x
    {-1, 0}, {21 * 2, 0},  // 15: 0000 001x
    {22 * 2, 0}, {23 * 2, 0},  // 16: 0000 010x
    {0, 15}, {0, 14},  // 17: 0000 011x
    {0, 13}, {0, 12},  // 18: 0000 100x
    {0, 11}, {0, 10},  // 19: 0000 101x
    {24 * 2, 0}, {25 * 2, 0},  // 20: 0000 0001x
    {26 * 2, 0}, {27 * 2, 0},  // 21: 0000 0011x
    {28 * 2, 0}, {29 * 2, 0},  // 22: 0000 0100x
    {30 * 2, 0}, {31 * 2, 0},  // 23: 0000 0101x
    {32 * 2, 0}, {-1, 0},  // 24: 0000 0001 0x
    {-1, 0}, {33 * 2, 0},  // 25: 0000 0001 1x
    {34 * 2, 0}, {35 * 2, 0},  // 26: 0000 0011 0x
    {36 * 2, 0}, {37 * 2, 0},  // 27: 0000 0011 1x
    {38 * 2, 0}, {39 * 2, 0},  // 28: 0000 0100 0x
    {0, 21}, {0, 20},  // 29: 0000 0100 1x
    {0, 19}, {0, 18},  // 30: 0000 0101 0x
    {0, 17}, {0, 16},  // 31: 0000 0101 1x
    {0, 35}, {-1, 0},  // 32: 0000 0001 00x
    {-1, 0}, {0, 34},  // 33: 0000 0001 11x
    {0, 33}, {0, 32},  // 34: 0000 0011 00x
    {0, 31}, {0, 30},  // 35: 0000 0011 01x
    {0, 29}, {0, 28},  // 36: 0000 0011 10x
    {0, 27}, {0, 26},  // 37: 0000 0011 11x
    {0, 25}, {0, 24},  // 38: 0000 0100 00x
    {0, 23}, {0, 22},  // 39: 0000 0100 01x
};

constexpr CodeTreeEntry MACROBLOCK_TYPE_INTRA_TREE[] = {
    {1 * 2, 0}, {0, 0x01},  // 0: x
    {-1, 0}, {0, 0x11},  // 1: 0x
};

constexpr CodeTreeEntry MACROBLOCK_TYPE_PREDICTIVE_TREE[] = {
    {1 * 2, 0}, {0, 0x0a},  // 0: x
    {2 * 2, 0}, {0, 0x02},  // 1: 0x
    {3 * 2, 0}, {0, 0x08},  // 2: 00x
    {4 * 2, 0}, {5 * 2, 0},  // 3: 000x
    {6 * 2, 0}, {0, 0x12},  // 4: 0000x
    {0, 0x1a}, {0, 0x01},  // 5: 0001x
    {-1, 0}, {0, 0x11},  // 6: 0000 0x
};

constexpr CodeTreeEntry MACROBLOCK_TYPE_BIDIRECTIONAL_TREE[] = {
    {1 * 2, 0}, {2 * 2, 0},  // 0: x
    {3 * 2, 0}, {4 * 2, 0},  // 1: 0x
    {0, 0x0c}, {0, 0x0e},  // 2: 1x
    {5 * 2, 0}, {6 * 2, 0},  // 3: 00x
    {0, 0x04}, {0, 0x06},  // 4: 01x
    {7 * 2, 0}, {8 * 2, 0},  // 5: 000x
    {0, 0x08}, {0, 0x0a},  // 6: 001x
    {9 * 2, 0}, {10 * 2, 0},  // 7: 0000x
    {0, 0x1e}, {0, 0x01},  // 8: 0001x
    {-1, 0}, {0, 0x11},  // 9: 0000 0x
    {0, 0x16}, {0, 0x1a},  // 10: 0000 1x
};

constexpr CodeTreeEntry CODED_BLOCK_PATTERN_TREE[] = {
    {1 * 2, 0}, {2 * 2, 0},  // 0: x
    {3 * 2, 0}, {4 * 2, 0},  // 1: 0x
    {5 * 2, 0}, {6 * 2, 0},  // 2: 1x
    {7 * 2, 0}, {8 * 2, 0},  // 3: 00x
    {9 * 2, 0}, {10 * 2, 0},  // 4: 01x
    {11 * 2, 0}, {12 * 2, 0},  // 5: 10x
    {13 * 2, 0}, {0, 60},  // 6: 11x
    {14 * 2, 0}, {15 * 2, 0},  // 7: 000x
    {16 * 2, 0}, {17 * 2, 0},  // 8: 001x
    {18 * 2, 0}, {19 * 2, 0},  // 9: 010x
    {20 * 2, 0}, {21 * 2, 0},  // 10: 011x
    {22 * 2, 0}, {23 * 2, 0},  // 11: 100x
    {0, 32}, {0, 16},  // 12: 101x
    {0, 8}, {0, 4},  // 13: 110x
    {24 * 2, 0}, {25 * 2, 0},  // 14: 0000x
    {26 * 2, 0}, {27 * 2, 0},  // 15: 0001x
    {28 * 2, 0}, {29 * 2, 0},  // 16: 0010x
    {30 * 2, 0}, {31 * 2, 0},  // 17: 0011x
    {0, 62}, {0, 2},  // 18: 0100x
    {0, 61}, {0, 1},  // 19: 0101x
    {0, 56}, {0, 52},  // 20: 0110x
    {0, 44}, {0, 28},  // 21: 0111x
    {0, 40}, {0, 20},  // 22: 1000x
    {0, 48}, {0, 12},  // 23: 1001x
    {32 * 2, 0}, {33 * 2, 0},  // 24: 0000 0x
    {34 * 2, 0}, {35 * 2, 0},  // 25: 0000 1x
    {36 * 2, 0}, {37 * 2, 0},  // 26: 0001 0x
    {38 * 2, 0}, {39 * 2, 0},  // 27: 0001 1x
    {40 * 2, 0}, {41 * 2, 0},  // 28: 0010 0x
    {42 * 2, 0}, {43 * 2, 0},  // 29: 0010 1x
    {0, 63}, {0, 3},  // 30: 0011 0x
    {0, 36}, {0, 24},  // 31: 0011 1x
    {44 * 2, 0}, {45 * 2, 0},  // 32: 0000 00x
    {46 * 2, 0}, {47 * 2, 0},  // 33: 0000 01x
    {48 * 2, 0}, {49 * 2, 0},  // 34: 0000 10x
    {50 * 2, 0}, {51 * 2, 0},  // 35: 0000 11x
    {52 * 2, 0}, {53 * 2, 0},  // 36: 0001 00x
    {54 * 2, 0}, {55 * 2, 0},  // 37: 0001 01x
    {56 * 2, 0}, {57 * 2, 0},  // 38: 0001 10x
    {58 * 2, 0}, {59 * 2, 0},  // 39: 0001 11x
    {0, 34}, {0, 18},  // 40: 0010 00x
    {0, 10}, {0, 6},  // 41: 0010 01x
    {0, 33}, {0, 17},  // 42: 0010 10x
    {0, 9}, {0, 5},  // 43: 0010 11x
    {-1, 0}, {60 * 2, 0},  // 44: 0000 000x
    {61 * 2, 0}, {62 * 2, 0},  // 45: 0000 001x
    {0, 58}, {0, 54},  // 46: 0000 010x
    {0, 46}, {0, 30},  // 47: 0000 011x
    {0, 57}, {0, 53},  // 48: 0000 100x
    {0, 45}, {0, 29},  // 49: 0000 101x
    {0, 38}, {0, 26},  // 50: 0000 110x
    {0, 37}, {0, 25},  // 51: 0000 111x
    {0, 43}, {0, 23},  // 52: 0001 000x
    {0, 51}, {0, 15},  // 53: 0001 001x
    {0, 42}, {0, 22},  // 54: 0001 010x
    {0, 50}, {0, 14},  // 55: 0001 011x
    {0, 41}, {0, 21},  // 56: 0001 100x
    {0, 49}, {0, 13},  // 57: 0001 101x
    {0, 35}, {0, 19},  // 58: 0001 110x
    {0, 11}, {0, 7},  // 59: 0001 111x
    {0, 39}, {0, 27},  // 60: 0000 0001x
    {0, 59}, {0, 55},  // 61: 0000 0010x
    {0, 47}, {0, 31},  // 62: 0000 0011x
};

constexpr CodeTreeEntry MOTION_CODE_TREE[] = {
    {1 * 2, 0}, {0, 0},  // 0: x
    {2 * 2, 0}, {3 * 2, 0},  // 1: 0x
    {4 * 2, 0}, {5 * 2, 0},  // 2: 00x
    {0, 1}, {0, -1},  // 3: 01x
    {6 * 2, 0}, {7 * 2, 0},  // 4: 000x
    {0, 2}, {0, -2},  // 5: 001x
    {8 * 2, 0}, {9 * 2, 0},  // 6: 0000x
    {0, 3}, {0, -3},  // 7: 0001x
    {10 * 2, 0}, {11 * 2, 0},  // 8: 0000 0x
    {12 * 2, 0}, {13 * 2, 0},  // 9: 0000 1x
    {-1, 0}, {14 * 2, 0},  // 10: 0000 00x
    {15 * 2, 0}, {16 * 2, 0},  // 11: 0000 01x
    {17 * 2, 0}, {18 * 2, 0},  // 12: 0000 10x
    {0, 4}, {0, -4},  // 13: 0000 11x
    {-1, 0}, {19 * 2, 0},  // 14: 0000 001x
    {20 * 2, 0}, {21 * 2, 0},  // 15: 0000 010x
    {0, 7}, {0, -7},  // 16: 0000 011x
    {0, 6}, {0, -6},  // 17: 0000 100x
    {0, 5}, {0, -5},  // 18: 0000 101x
    {22 * 2, 0}, {23 * 2, 0},  // 19: 0000 0011x
    {24 * 2, 0}, {25 * 2, 0},  // 20: 0000 0100x
    {26 * 2, 0}, {27 * 2, 0},  // 21: 0000 0101x
    {28 * 2, 0}, {29 * 2, 0},  // 22: 0000 0011 0x
    {30 * 2, 0}, {31 * 2, 0},  // 23: 0000 0011 1x
    {32 * 2, 0}, {33 * 2, 0},  // 24: 0000 0100 0x
    {0, 10}, {0, -10},  // 25: 0000 0100 1x
    {0, 9}, {0, -9},  // 26: 0000 0101 0x
    {0, 8}, {0, -8},  // 27: 0000 0101 1x
    {0, 16}, {0, -16},  // 28: 0000 0011 00x
    {0, 15}, {0, -15},  // 29: 0000 0011 01x
    {0, 14}, {0, -14},  // 30: 0000 0011 10x
    {0, 13}, {0, -13},  // 31: 0000 0011 11x
    {0, 12}, {0, -12},  // 32: 0000 0100 00x
    {0, 11}, {0, -11},  // 33: 0000 0100 01x
};

constexpr CodeTreeEntry DC_SIZE_LUMINANCE_TREE[] = {
    {1 * 2, 0}, {2 * 2, 0},  // 0: x
    {0, 1}, {0, 2},  // 1: 0x
    {3 * 2, 0}, {4 * 2, 0},  // 2: 1x
    {0, 0}, {0, 3},  // 3: 10x
    {0, 4}, {5 * 2, 0},  // 4: 11x
    {0, 5}, {6 * 2, 0},  // 5: 111x
    {0, 6}, {7 * 2, 0},  // 6: 1111x
    {0, 7}, {8 * 2, 0},  // 7: 1111 1x
    {0, 8}, {-1, 0},  // 8: 1111 11x
};

constexpr CodeTreeEntry DC_SIZE_CHROMINANCE_TREE[] = {
    {1 * 2, 0}, {2 * 2, 0},  // 0: x
    {0, 0}, {0, 1},  // 1: 0x
    {0, 2}, {3 * 2, 0},  // 2: 1x
    {0, 3}, {4 * 2, 0},  // 3: 11x
    {0, 4}, {5 * 2, 0},  // 4: 111x
    {0, 5}, {6 * 2, 0},  // 5: 1111x
    {0, 6}, {7 * 2, 0},  // 6: 1111 1x
    {0, 7}, {8 * 2, 0},  // 7: 1111 11x
    {0, 8}, {-1, 0},  // 8: 1111 111x
};

constexpr CodeTreeEntry COEFFICIENT_TREE[] = {
    {1 * 2, 0}, {0, 0x0001},  // 0: x
    {2 * 2, 0}, {3 * 2, 0},  // 1: 0x
    {4 * 2, 0}, {5 * 2, 0},  // 2: 00x
    {6 * 2, 0}, {0, 0x0101},  // 3: 01x
    {7 * 2, 0}, {8 * 2, 0},  // 4: 000x
    {9 * 2, 0}, {10 * 2, 0},  // 5: 001x
    {0, 0x0002}, {0, 0x0201},  // 6: 010x
    {11 * 2, 0}, {12 * 2, 0},  // 7: 0000x
    {13 * 2, 0}, {14 * 2, 0},  // 8: 0001x
    {15 * 2, 0}, {0, 0x0003},  // 9: 0010x
    {0, 0x0401}, {0, 0x0301},  // 10: 0011x
    {16 * 2, 0}, {0, -1},  // 11: 0000 0x
    {17 * 2, 0}, {18 * 2, 0},  // 12: 0000 1x
    {0, 0x0701}, {0, 0x0601},  // 13: 0001 0x
    {0, 0x0102}, {0, 0x0501},  // 14: 0001 1x
    {19 * 2, 0}, {20 * 2, 0},  // 15: 0010 0x
    {21 * 2, 0}, {22 * 2, 0},  // 16: 0000 00x
    {0, 0x0202}, {0, 0x0901},  // 17: 0000 10x
    {0, 0x0004}, {0, 0x0801},  // 18: 0000 11x
    {23 * 2, 0}, {24 * 2, 0},  // 19: 0010 00x
    {25 * 2, 0}, {26 * 2, 0},  // 20: 0010 01x
    {27 * 2, 0}, {28 * 2, 0},  // 21: 0000 000x
    {29 * 2, 0}, {30 * 2, 0},  // 22: 0000 001x
    {0, 0x0d01}, {0, 0x0006},  // 23: 0010 000x
    {0, 0x0c01}, {0, 0x0b01},  // 24: 0010 001x
    {0, 0x0302}, {0, 0x0103},  // 25: 0010 010x
    {0, 0x0005}, {0, 0x0a01},  // 26: 0010 011x
    {31 * 2, 0}, {32 * 2, 0},  // 27: 0000 0000x
    {33 * 2, 0}, {34 * 2, 0},  // 28: 0000 0001x
    {35 * 2, 0}, {36 * 2, 0},  // 29: 0000 0010x
    {37 * 2, 0}, {38 * 2, 0},  // 30: 0000 0011x
    {39 * 2, 0}, {40 * 2, 0},  // 31: 0000 0000 0x
    {41 * 2, 0}, {42 * 2, 0},  // 32: 0000 0000 1x
    {43 * 2, 0}, {44 * 2, 0},  // 33: 0000 0001 0x
    {45 * 2, 0}, {46 * 2, 0},  // 34: 0000 0001 1x
    {0, 0x1001}, {0, 0x0502},  // 35: 0000 0010 0x
    {0, 0x0007}, {0, 0x0203},  // 36: 0000 0010 1x
    {0, 0x0104}, {0, 0x0f01},  // 37: 0000 0011 0x
    {0, 0x0e01}, {0, 0x0402},  // 38: 0000 0011 1x
    {47 * 2, 0}, {48 * 2, 0},  // 39: 0000 0000 00x
    {49 * 2, 0}, {50 * 2, 0},  // 40: 0000 0000 01x
    {51 * 2, 0}, {52 * 2, 0},  // 41: 0000 0000 10x
    {53 * 2, 0}, {54 * 2, 0},  // 42: 0000 0000 11x
    {55 * 2, 0}, {56 * 2, 0},  // 43: 0000 0001 00x
    {57 * 2, 0}, {58 * 2, 0},  // 44: 0000 0001 01x
    {59 * 2, 0}, {60 * 2, 0},  // 45: 0000 0001 10x
    {61 * 2, 0}, {62 * 2, 0},  // 46: 0000 0001 11x
    {-1, 0}, {63 * 2, 0},  // 47: 0000 0000 000x
    {64 * 2, 0}, {65 * 2, 0},  // 48: 0000 0000 001x
    {66 * 2, 0}, {67 * 2, 0},  // 49: 0000 0000 010x
    {68 * 2, 0}, {69 * 2, 0},  // 50: 0000 0000 011x
    {70 * 2, 0}, {71 * 2, 0},  // 51: 0000 0000 100x
    {72 * 2, 0}, {73 * 2, 0},  // 52: 0000 0000 101x
    {74 * 2, 0}, {75 * 2, 0},  // 53: 0000 0000 110x
    {76 * 2, 0}, {77 * 2, 0},  // 54: 0000 0000 111x
    {0, 0x000b}, {0, 0x0802},  // 55: 0000 0001 000x
    {0, 0x0403}, {0, 0x000a},  // 56: 0000 0001 001x
    {0, 0x0204}, {0, 0x0702},  // 57: 0000 0001 010x
    {0, 0x1501}, {0, 0x1401},  // 58: 0000 0001 011x
    {0, 0x0009}, {0, 0x1301},  // 59: 0000 0001 100x
    {0, 0x1201}, {0, 0x0105},  // 60: 0000 0001 101x
    {0, 0x0303}, {0, 0x0008},  // 61: 0000 0001 110x
    {0, 0x0602}, {0, 0x1101},  // 62: 0000 0001 111x
    {78 * 2, 0}, {79 * 2, 0},  // 63: 0000 0000 0001x
    {80 * 2, 0}, {81 * 2, 0},  // 64: 0000 0000 0010x
    {82 * 2, 0}, {83 * 2, 0},  // 65: 0000 0000 0011x
    {84 * 2, 0}, {85 * 2, 0},  // 66: 0000 0000 0100x
    {86 * 2, 0}, {87 * 2, 0},  // 67: 0000 0000 0101x
    {88 * 2, 0}, {89 * 2, 0},  // 68: 0000 0000 0110x
    {90 * 2, 0}, {91 * 2, 0},  // 69: 0000 0000 0111x
    {0, 0x0a02}, {0, 0x0902},  // 70: 0000 0000 1000x
    {0, 0x0503}, {0, 0x0304},  // 71: 0000 0000 1001x
    {0, 0x0205}, {0, 0x0107},  // 72: 0000 0000 1010x
    {0, 0x0106}, {0, 0x000f},  // 73: 0000 0000 1011x
    {0, 0x000e}, {0, 0x000d},  // 74: 0000 0000 1100x
    {0, 0x000c}, {0, 0x1a01},  // 75: 0000 0000 1101x
    {0, 0x1901}, {0, 0x1801},  // 76: 0000 0000 1110x
    {0, 0x1701}, {0, 0x1601},  // 77: 0000 0000 1111x
    {92 * 2, 0}, {93 * 2, 0},  // 78: 0000 0000 0001 0x
    {94 * 2, 0}, {95 * 2, 0},  // 79: 0000 0000 0001 1x
    {96 * 2, 0}, {97 * 2, 0},  // 80: 0000 0000 0010 0x
    {98 * 2, 0}, {99 * 2, 0},  // 81: 0000 0000 0010 1x
    {100 * 2, 0}, {101 * 2, 0},  // 82: 0000 0000 0011 0x
    {102 * 2, 0}, {103 * 2, 0},  // 83: 0000 0000 0011 1x
    {0, 0x001f}, {0, 0x001e},  // 84: 0000 0000 0100 0x
    {0, 0x001d}, {0, 0x001c},  // 85: 0000 0000 0100 1x
    {0, 0x001b}, {0, 0x001a},  // 86: 0000 0000 0101 0x
    {0, 0x0019}, {0, 0x0018},  // 87: 0000 0000 0101 1x
    {0, 0x0017}, {0, 0x0016},  // 88: 0000 0000 0110 0x
    {0, 0x0015}, {0, 0x0014},  // 89: 0000 0000 0110 1x
    {0, 0x0013}, {0, 0x0012},  // 90: 0000 0000 0111 0x
    {0, 0x0011}, {0, 0x0010},  // 91: 0000 0000 0111 1x
    {104 * 2, 0}, {105 * 2, 0},  // 92: 0000 0000 0001 00x
    {106 * 2, 0}, {107 * 2, 0},  // 93: 0000 0000 0001 01x
    {108 * 2, 0}, {109 * 2, 0},  // 94: 0000 0000 0001 10x
    {110 * 2, 0}, {111 * 2, 0},  // 95: 0000 0000 0001 11x
    {0, 0x0028}, {0, 0x0027},  // 96: 0000 0000 0010 00x
    {0, 0x0026}, {0, 0x0025},  // 97: 0000 0000 0010 01x
    {0, 0x0024}, {0, 0x0023},  // 98: 0000 0000 0010 10x
    {0, 0x0022}, {0, 0x0021},  // 99: 0000 0000 0010 11x
    {0, 0x0020}, {0, 0x010e},  // 100: 0000 0000 0011 00x
    {0, 0x010d}, {0, 0x010c},  // 101: 0000 0000 0011 01x
    {0, 0x010b}, {0, 0x010a},  // 102: 0000 0000 0011 10x
    {0, 0x0109}, {0, 0x0108},  // 103: 0000 0000 0011 11x
    {0, 0x0112}, {0, 0x0111},  // 104: 0000 0000 0001 000x
    {0, 0x0110}, {0, 0x010f},  // 105: 0000 0000 0001 001x
    {0, 0x0603}, {0, 0x1002},  // 106: 0000 0000 0001 010x
    {0, 0x0f02}, {0, 0x0e02},  // 107: 0000 0000 0001 011x
    {0, 0x0d02}, {0, 0x0c02},  // 108: 0000 0000 0001 100x
    {0, 0x0b02}, {0, 0x1f01},  // 109: 0000 0000 0001 101x
    {0, 0x1e01}, {0, 0x1d01},  // 110: 0000 0000 0001 110x
    {0, 0x1c01}, {0, 0x1b01},  // 111: 0000 0000 0001 111x
};

// --- MPEG-2's codes (13818-2 Annex B)

constexpr CodeText DC_SIZE_LUMINANCE_MPEG2_CODES[12] = {
    {"100", 0, 0},     {"00", 1, 0},      {"01", 2, 0},       {"101", 3, 0},       {"110", 4, 0},        {"1110", 5, 0},
    {"11110", 6, 0},   {"111110", 7, 0},  {"1111110", 8, 0},  {"11111110", 9, 0},  {"111111110", 10, 0}, {"111111111", 11, 0},
};

constexpr CodeText DC_SIZE_CHROMINANCE_MPEG2_CODES[12] = {
    {"00", 0, 0},      {"01", 1, 0},       {"10", 2, 0},        {"110", 3, 0},        {"1110", 4, 0},        {"11110", 5, 0},
    {"111110", 6, 0},  {"1111110", 7, 0},  {"11111110", 8, 0},  {"111111110", 9, 0},  {"1111111110", 10, 0}, {"1111111111", 11, 0},
};

// Table B-15 in the standard's order: each code's run and level, the end of the block and the escape as markers.
constexpr CodeText INTRA_COEFFICIENT_ONE_CODES[113] = {
    {"0110", 0, RUN_END_OF_BLOCK},
    {"000001", 0, RUN_ESCAPE},
    {"10", 1, 0},
    {"010", 1, 1},
    {"110", 2, 0},
    {"00101", 1, 2},
    {"0111", 3, 0},
    {"00111", 1, 3},
    {"000110", 1, 4},
    {"00110", 2, 1},
    {"000111", 1, 5},
    {"0000110", 1, 6},
    {"0000100", 1, 7},
    {"11100", 4, 0},
    {"0000111", 2, 2},
    {"0000101", 1, 8},
    {"1111000", 1, 9},
    {"11101", 5, 0},
    {"000101", 6, 0},
    {"1111001", 3, 1},
    {"00100110", 2, 3},
    {"1111010", 1, 10},
    {"00100001", 1, 11},
    {"00100101", 1, 12},
    {"00100100", 1, 13},
    {"000100", 7, 0},
    {"00100111", 4, 1},
    {"11111100", 3, 2},
    {"11111101", 2, 4},
    {"000000100", 2, 5},
    {"000000101", 1, 14},
    {"000000111", 1, 15},
    {"0000001101", 1, 16},
    {"1111011", 8, 0},
    {"1111100", 9, 0},
    {"00100011", 10, 0},
    {"00100010", 11, 0},
    {"00100000", 5, 1},
    {"0000001100", 4, 2},
    {"000000011100", 3, 3},
    {"000000010010", 3, 4},
    {"000000011110", 2, 6},
    {"000000010101", 2, 7},
    {"000000010001", 2, 8},
    {"000000011111", 1, 17},
    {"000000011010", 1, 18},
    {"000000011001", 1, 19},
    {"000000010111", 1, 20},
    {"000000010110", 1, 21},
    {"11111010", 12, 0},
    {"11111011", 13, 0},
    {"11111110", 14, 0},
    {"11111111", 15, 0},
    {"0000000010110", 6, 1},
    {"0000000010101", 7, 1},
    {"0000000010100", 5, 2},
    {"0000000010011", 4, 3},
    {"0000000010010", 3, 5},
    {"0000000010001", 2, 9},
    {"0000000010000", 2, 10},
    {"0000000011111", 1, 22},
    {"0000000011110", 1, 23},
    {"0000000011101", 1, 24},
    {"0000000011100", 1, 25},
    {"0000000011011", 1, 26},
    {"00000000011111", 16, 0},
    {"00000000011110", 17, 0},
    {"00000000011101", 18, 0},
    {"00000000011100", 19, 0},
    {"00000000011011", 20, 0},
    {"00000000011010", 21, 0},
    {"00000000011001", 22, 0},
    {"00000000011000", 23, 0},
    {"00000000010111", 24, 0},
    {"00000000010110", 25, 0},
    {"00000000010101", 26, 0},
    {"00000000010100", 27, 0},
    {"00000000010011", 28, 0},
    {"00000000010010", 29, 0},
    {"00000000010001", 30, 0},
    {"00000000010000", 31, 0},
    {"000000000011000", 32, 0},
    {"000000000010111", 33, 0},
    {"000000000010110", 34, 0},
    {"000000000010101", 35, 0},
    {"000000000010100", 36, 0},
    {"000000000010011", 37, 0},
    {"000000000010010", 38, 0},
    {"000000000010001", 39, 0},
    {"000000000010000", 40, 0},
    {"000000000011111", 8, 1},
    {"000000000011110", 9, 1},
    {"000000000011101", 10, 1},
    {"000000000011100", 11, 1},
    {"000000000011011", 12, 1},
    {"000000000011010", 13, 1},
    {"000000000011001", 14, 1},
    {"0000000000010011", 15, 1},
    {"0000000000010010", 16, 1},
    {"0000000000010001", 17, 1},
    {"0000000000010000", 18, 1},
    {"0000000000010100", 3, 6},
    {"0000000000011010", 2, 11},
    {"0000000000011001", 2, 12},
    {"0000000000011000", 2, 13},
    {"0000000000010111", 2, 14},
    {"0000000000010110", 2, 15},
    {"0000000000010101", 2, 16},
    {"0000000000011111", 1, 27},
    {"0000000000011110", 1, 28},
    {"0000000000011101", 1, 29},
    {"0000000000011100", 1, 30},
    {"0000000000011011", 1, 31},
};

// --- Scan orders, matrices and scales (pl_mpeg's zig-zag and matrices; MPEG-2's alternate scan and scales)

constexpr std::array<uint8_t, 64> ZIG_ZAG = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

namespace {

// Figure 7-2 gives each coefficient's place in the alternate scan, in row order; ALTERNATE_SCAN is its inverse.
constexpr std::array<uint8_t, 64> ALTERNATE_SCAN_PLACES = {
    0,  4,  6,  20, 22, 36, 38, 52, 1,  5,  7,  21, 23, 37, 39, 53, 2,  8,  19, 24, 34, 40, 50, 54, 3,  9,  18, 25, 35, 41, 51, 55,
    10, 17, 26, 30, 42, 46, 56, 60, 11, 16, 27, 31, 43, 47, 57, 61, 12, 15, 28, 32, 44, 48, 58, 62, 13, 14, 29, 33, 45, 49, 59, 63,
};

// The coefficient at each place of a scan given as each coefficient's place; a place given twice stops the compilation
// (a throw cannot be evaluated at compile time).
constexpr std::array<uint8_t, 64> InvertScan(const std::array<uint8_t, 64> &places)
{
    std::array<uint8_t, 64> scan{};
    std::array<bool, 64> taken{};
    for (size_t coefficient = 0; coefficient < 64; coefficient++) {
        if (places[coefficient] >= 64 || taken[places[coefficient]])
            throw "a scan gives a place twice";
        taken[places[coefficient]] = true;
        scan[places[coefficient]] = static_cast<uint8_t>(coefficient);
    }
    return scan;
}

}  // namespace

constexpr std::array<uint8_t, 64> ALTERNATE_SCAN = InvertScan(ALTERNATE_SCAN_PLACES);

constexpr std::array<std::array<uint8_t, 32>, 2> QUANTISER_SCALES = {{
    {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112},
}};

constexpr std::array<uint8_t, 64> DEFAULT_INTRA_MATRIX = {
    8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83,
};

constexpr std::array<uint8_t, 64> DEFAULT_NON_INTRA_MATRIX = {
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
};

constexpr std::array<uint8_t, 64> PREMULTIPLIER = {
    32, 44, 42, 38, 32, 25, 17, 9,  44, 62, 58, 52, 44, 35, 24, 12, 42, 58, 55, 49, 42, 33, 23, 12, 38, 52, 49, 44, 38, 30, 20, 10,
    32, 44, 42, 38, 32, 25, 17, 9,  25, 35, 33, 30, 25, 20, 14, 7,  17, 24, 23, 20, 17, 14, 9,  5,  9,  12, 12, 10, 9,  7,  5,  2,
};

// --- Building the lookup tables

namespace {

// A code: its bits (the first in the highest place), its length, and the entry it decodes to.
struct Code {
    uint32_t bits;
    uint8_t length;
    int16_t value;
    uint8_t run;
    bool valid;  // false for a tree's "no code" branch
};

// The codes of one table; no tree has more leaves than this.
constexpr size_t MOST_CODES = 512;

struct CodeList {
    std::array<Code, MOST_CODES> codes{};
    size_t count = 0;

    constexpr void Add(const Code &code)
    {
        codes[count++] = code;
    }
};

// Adds the leaves below node of tree (bits and length lead to node) to list, in the order of their bits.
constexpr void CollectCodes(const CodeTreeEntry *tree, int node, uint32_t bits, uint8_t length, CodeList &list)
{
    for (uint32_t bit = 0; bit < 2; bit++) {
        const CodeTreeEntry &entry = tree[node + static_cast<int>(bit)];
        const uint32_t leafBits = bits << 1 | bit;
        const auto leafLength = static_cast<uint8_t>(length + 1);
        if (entry.next > 0)
            CollectCodes(tree, entry.next, leafBits, leafLength, list);
        else
            list.Add(Code{leafBits, leafLength, entry.next < 0 ? int16_t{0} : entry.value, 0, entry.next == 0});
    }
}

constexpr CodeList CodesOf(const CodeTreeEntry *tree)
{
    CodeList list;
    CollectCodes(tree, 0, 0, 0, list);
    return list;
}

// The DCT coefficient codes with their sign bits, for the first coefficient of a non-intra block or for any other one.
constexpr CodeList CoefficientCodes(bool first)
{
    const CodeList tree = CodesOf(COEFFICIENT_TREE);
    CodeList list;
    for (size_t index = 0; index < tree.count; index++) {
        const Code &code = tree.codes[index];
        if (!code.valid) {
            list.Add(Code{code.bits, code.length, 0, RUN_INVALID, false});
        } else if (code.value == 0x0001 && code.length == 1) {
            if (first) {
                list.Add(Code{0b10, 2, 1, 0, true});
                list.Add(Code{0b11, 2, -1, 0, true});
            } else {
                list.Add(Code{0b10, 2, 0, RUN_END_OF_BLOCK, true});
                list.Add(Code{0b110, 3, 1, 0, true});
                list.Add(Code{0b111, 3, -1, 0, true});
            }
        } else if (code.value == -1) {
            list.Add(Code{code.bits, code.length, 0, RUN_ESCAPE, true});
        } else {
            const auto run = static_cast<uint8_t>(code.value >> 8);
            const auto level = static_cast<int16_t>(code.value & 0xFF);
            const auto length = static_cast<uint8_t>(code.length + 1);
            list.Add(Code{code.bits << 1, length, level, run, true});
            list.Add(Code{code.bits << 1 | 1, length, static_cast<int16_t>(-level), run, true});
        }
    }
    return list;
}

// The codes of a list of MPEG-2's; with signs, each code is two, its sign bit after it ('1' negative). A marker's code
// has no sign bit.
template <size_t Count>
constexpr CodeList CodesOfTexts(const CodeText (&texts)[Count], bool signs)
{
    CodeList list;
    for (const CodeText &text : texts) {
        uint32_t bits = 0;
        uint8_t length = 0;
        for (const char *bit = text.bits; *bit != '\0'; bit++) {
            bits = bits << 1 | (*bit == '1' ? 1u : 0u);
            length++;
        }
        if (!signs || text.run >= RUN_END_OF_BLOCK) {
            list.Add(Code{bits, length, text.value, text.run, true});
            continue;
        }
        const auto signedLength = static_cast<uint8_t>(length + 1);
        list.Add(Code{bits << 1, signedLength, text.value, text.run, true});
        list.Add(Code{bits << 1 | 1, signedLength, static_cast<int16_t>(-text.value), text.run, true});
    }
    return list;
}

// For each primary index, how many bits the secondary table of the codes it begins is indexed by (0 for none).
template <uint32_t PrimaryBits>
constexpr std::array<uint8_t, size_t{1} << PrimaryBits> SecondaryBitsOf(const CodeList &list)
{
    std::array<uint8_t, size_t{1} << PrimaryBits> bits{};
    for (size_t index = 0; index < list.count; index++) {
        const Code &code = list.codes[index];
        if (code.length <= PrimaryBits)
            continue;
        const uint32_t prefix = code.bits >> (code.length - PrimaryBits);
        bits[prefix] = std::max(bits[prefix], static_cast<uint8_t>(code.length - PrimaryBits));
    }
    return bits;
}

template <uint32_t PrimaryBits>
constexpr size_t SecondaryEntriesOf(const CodeList &list)
{
    size_t entries = 0;
    for (uint8_t bits : SecondaryBitsOf<PrimaryBits>(list)) {
        if (bits > 0)
            entries += size_t{1} << bits;
    }
    return entries;
}

template <uint32_t PrimaryBits, size_t SecondaryEntries>
constexpr CodeTable<PrimaryBits, SecondaryEntries> BuildTable(const CodeList &list)
{
    // A table whose size video_code_tables.h does not declare as the codes need (an empty secondary table has an
    // entry) stops the compilation here: a throw cannot be evaluated at compile time.
    if (std::max<size_t>(1, SecondaryEntriesOf<PrimaryBits>(list)) != SecondaryEntries)
        throw "the secondary table's size in video_code_tables.h is not the one its codes need";
    CodeTable<PrimaryBits, SecondaryEntries> table{};
    const auto secondaryBits = SecondaryBitsOf<PrimaryBits>(list);
    // Bits that begin no code read as an invalid one of the primary table's length (a tree leaves no such bits).
    for (CodeEntry &entry : table.primary)
        entry = CodeEntry{0, RUN_INVALID, static_cast<uint8_t>(PrimaryBits)};
    std::array<uint16_t, size_t{1} << PrimaryBits> offsets{};
    size_t next = 0;
    for (size_t prefix = 0; prefix < secondaryBits.size(); prefix++) {
        if (secondaryBits[prefix] == 0)
            continue;
        offsets[prefix] = static_cast<uint16_t>(next);
        table.primary[prefix] = CodeEntry{static_cast<int16_t>(next), secondaryBits[prefix], 0};
        for (size_t slot = 0; slot < (size_t{1} << secondaryBits[prefix]); slot++)
            table.secondary[next + slot] = CodeEntry{0, RUN_INVALID, static_cast<uint8_t>(PrimaryBits + secondaryBits[prefix])};
        next += size_t{1} << secondaryBits[prefix];
    }
    for (size_t index = 0; index < list.count; index++) {
        const Code &code = list.codes[index];
        const CodeEntry entry{code.value, code.run, code.length};
        if (code.length <= PrimaryBits) {
            const uint32_t spread = PrimaryBits - code.length;
            const uint32_t first = code.bits << spread;
            for (uint32_t slot = 0; slot < (1u << spread); slot++)
                table.primary[first + slot] = entry;
            continue;
        }
        const uint32_t restLength = code.length - PrimaryBits;
        const uint32_t prefix = code.bits >> restLength;
        const uint32_t rest = code.bits & ((1u << restLength) - 1);
        const uint32_t spread = secondaryBits[prefix] - restLength;
        const uint32_t first = offsets[prefix] + (rest << spread);
        for (uint32_t slot = 0; slot < (1u << spread); slot++)
            table.secondary[first + slot] = entry;
    }
    return table;
}

constexpr CodeList ADDRESS_INCREMENT_CODES = CodesOf(MACROBLOCK_ADDRESS_INCREMENT_TREE);
constexpr CodeList TYPE_INTRA_CODES = CodesOf(MACROBLOCK_TYPE_INTRA_TREE);
constexpr CodeList TYPE_PREDICTIVE_CODES = CodesOf(MACROBLOCK_TYPE_PREDICTIVE_TREE);
constexpr CodeList TYPE_BIDIRECTIONAL_CODES = CodesOf(MACROBLOCK_TYPE_BIDIRECTIONAL_TREE);
constexpr CodeList PATTERN_CODES = CodesOf(CODED_BLOCK_PATTERN_TREE);
constexpr CodeList MOTION_CODES = CodesOf(MOTION_CODE_TREE);
constexpr CodeList DC_LUMINANCE_CODES = CodesOf(DC_SIZE_LUMINANCE_TREE);
constexpr CodeList DC_CHROMINANCE_CODES = CodesOf(DC_SIZE_CHROMINANCE_TREE);
constexpr CodeList FIRST_COEFFICIENT_CODES = CoefficientCodes(true);
constexpr CodeList NEXT_COEFFICIENT_CODES = CoefficientCodes(false);
constexpr CodeList DC_LUMINANCE_MPEG2_CODES = CodesOfTexts(DC_SIZE_LUMINANCE_MPEG2_CODES, false);
constexpr CodeList DC_CHROMINANCE_MPEG2_CODES = CodesOfTexts(DC_SIZE_CHROMINANCE_MPEG2_CODES, false);
constexpr CodeList INTRA_COEFFICIENT_ONE_CODE_LIST = CodesOfTexts(INTRA_COEFFICIENT_ONE_CODES, true);


}  // namespace

constexpr CodeTable<7, 54> MACROBLOCK_ADDRESS_INCREMENT_TABLE = BuildTable<7, 54>(ADDRESS_INCREMENT_CODES);
constexpr CodeTable<2, 1> MACROBLOCK_TYPE_INTRA_TABLE = BuildTable<2, 1>(TYPE_INTRA_CODES);
constexpr CodeTable<6, 1> MACROBLOCK_TYPE_PREDICTIVE_TABLE = BuildTable<6, 1>(TYPE_PREDICTIVE_CODES);
constexpr CodeTable<6, 1> MACROBLOCK_TYPE_BIDIRECTIONAL_TABLE = BuildTable<6, 1>(TYPE_BIDIRECTIONAL_CODES);
constexpr CodeTable<7, 36> CODED_BLOCK_PATTERN_TABLE = BuildTable<7, 36>(PATTERN_CODES);
constexpr CodeTable<7, 38> MOTION_CODE_TABLE = BuildTable<7, 38>(MOTION_CODES);
constexpr CodeTable<7, 1> DC_SIZE_LUMINANCE_TABLE = BuildTable<7, 1>(DC_LUMINANCE_CODES);
constexpr CodeTable<8, 1> DC_SIZE_CHROMINANCE_TABLE = BuildTable<8, 1>(DC_CHROMINANCE_CODES);
constexpr CodeTable<10, 240> FIRST_COEFFICIENT_TABLE = BuildTable<10, 240>(FIRST_COEFFICIENT_CODES);
constexpr CodeTable<10, 240> NEXT_COEFFICIENT_TABLE = BuildTable<10, 240>(NEXT_COEFFICIENT_CODES);
constexpr CodeTable<9, 1> DC_SIZE_LUMINANCE_MPEG2_TABLE = BuildTable<9, 1>(DC_LUMINANCE_MPEG2_CODES);
constexpr CodeTable<10, 1> DC_SIZE_CHROMINANCE_MPEG2_TABLE = BuildTable<10, 1>(DC_CHROMINANCE_MPEG2_CODES);
constexpr CodeTable<10, 228> INTRA_COEFFICIENT_TABLE_ONE = BuildTable<10, 228>(INTRA_COEFFICIENT_ONE_CODE_LIST);

// --- Walking a tree (the tests' reference)

CodeEntry WalkCodeTree(const CodeTreeEntry *tree, uint32_t bits)
{
    CodeTreeEntry state{0, 0};
    uint8_t length = 0;
    do {
        state = tree[state.next + static_cast<int>(bits >> 31)];
        bits <<= 1;
        length++;
    } while (state.next > 0);
    return CodeEntry{state.value, 0, length};
}

}  // namespace xodk::media::video
