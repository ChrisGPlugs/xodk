// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The SIMD implementation of the decoder's work on pixels (picture_operations.h): MMX, with the integer instructions
// SSE added to it on the Pentium III (pavgb, pshufw, movntq, prefetcht0, sfence). It is inline assembly because clang 19 and
// later build MMX's intrinsics from SSE2 instructions, which the Pentium III does not have. Every function gives the
// bytes the portable implementation (picture_operations.cpp) gives; tests/video_decoder_host compares them.
//
// The predictions work on columns 8 pixels wide (one MMX register), a 16 x 16 block as two of them:
//
//   - pavgb is (a + b + 1) >> 1, pl_mpeg's two-pixel average and its bidirectional average;
//   - the four-pixel average (a + b + c + d + 2) >> 2 is pavgb(x, y) of the pair averages x = pavgb(a, b) and
//     y = pavgb(c, d), less 1 where that rounds up once too often: where a pair's sum is odd ((a ^ b) | (c ^ d) has its
//     low bit set) and x + y is odd ((x ^ y) has its low bit set). So it is pavgb(x, y) - ((x ^ y) & ((a ^ b) | (c ^ d))
//     & 1), worked out over the cases of the two pairs' odd sums.
//
// MPEG-2's inverse transform is its section's comment.
//
// The functions leave the MMX registers in use; FinishSIMD (EMMS) ends that before floating point is used again.

#include "media/video/picture_operations.h"

#include "media/video/accurate_inverse_transform.h"

#if defined(__i386__) || defined(__x86_64__)

#include <cstddef>
#include <cstring>

namespace xodk::media::video {

namespace {

// The low bit of each byte, for the four-pixel average's correction.
alignas(8) constexpr uint64_t LOW_BITS = 0x0101010101010101ull;

// --- Motion compensation, one column of 8 pixels and rows rows (at least one)

template <bool Average>
void PredictColumnFull(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    if constexpr (Average) {
        asm volatile("1:\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "pavgb (%[destination]), %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "memory", "cc");
    } else {
        asm volatile("1:\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "memory", "cc");
    }
}

// The average of each pixel and the one to its right.
template <bool Average>
void PredictColumnRight(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    if constexpr (Average) {
        asm volatile("1:\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "movq 1(%[reference]), %%mm1\n\t"
                     "pavgb %%mm1, %%mm0\n\t"
                     "pavgb (%[destination]), %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "mm1", "memory", "cc");
    } else {
        asm volatile("1:\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "movq 1(%[reference]), %%mm1\n\t"
                     "pavgb %%mm1, %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "mm1", "memory", "cc");
    }
}

// The average of each pixel and the one below it: each row is loaded once and kept for the next (mm0).
template <bool Average>
void PredictColumnDown(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    if constexpr (Average) {
        asm volatile("movq (%[reference]), %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "1:\n\t"
                     "movq (%[reference]), %%mm1\n\t"
                     "movq %%mm1, %%mm2\n\t"
                     "pavgb %%mm0, %%mm1\n\t"
                     "pavgb (%[destination]), %%mm1\n\t"
                     "movq %%mm1, (%[destination])\n\t"
                     "movq %%mm2, %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "mm1", "mm2", "memory", "cc");
    } else {
        asm volatile("movq (%[reference]), %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "1:\n\t"
                     "movq (%[reference]), %%mm1\n\t"
                     "movq %%mm1, %%mm2\n\t"
                     "pavgb %%mm0, %%mm1\n\t"
                     "movq %%mm1, (%[destination])\n\t"
                     "movq %%mm2, %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch)
                     : "mm0", "mm1", "mm2", "memory", "cc");
    }
}

// The average of each pixel, the one to its right and the two below them, exact (see the file comment): mm0 and mm2
// hold the upper row's pair average x and its odd bits a ^ b, mm3 and mm5 the lower row's y and c ^ d, which become
// the upper row's for the next row.
template <bool Average>
void PredictColumnRightDown(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    if constexpr (Average) {
        asm volatile("movq %[lowBits], %%mm7\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "movq 1(%[reference]), %%mm1\n\t"
                     "movq %%mm0, %%mm2\n\t"
                     "pxor %%mm1, %%mm2\n\t"
                     "pavgb %%mm1, %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "1:\n\t"
                     "movq (%[reference]), %%mm3\n\t"
                     "movq 1(%[reference]), %%mm4\n\t"
                     "movq %%mm3, %%mm5\n\t"
                     "pxor %%mm4, %%mm5\n\t"
                     "pavgb %%mm4, %%mm3\n\t"
                     "movq %%mm0, %%mm6\n\t"
                     "pxor %%mm3, %%mm6\n\t"
                     "por %%mm5, %%mm2\n\t"
                     "pand %%mm2, %%mm6\n\t"
                     "pand %%mm7, %%mm6\n\t"
                     "pavgb %%mm3, %%mm0\n\t"
                     "psubb %%mm6, %%mm0\n\t"
                     "pavgb (%[destination]), %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "movq %%mm3, %%mm0\n\t"
                     "movq %%mm5, %%mm2\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch), [lowBits] "m"(LOW_BITS)
                     : "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7", "memory", "cc");
    } else {
        asm volatile("movq %[lowBits], %%mm7\n\t"
                     "movq (%[reference]), %%mm0\n\t"
                     "movq 1(%[reference]), %%mm1\n\t"
                     "movq %%mm0, %%mm2\n\t"
                     "pxor %%mm1, %%mm2\n\t"
                     "pavgb %%mm1, %%mm0\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "1:\n\t"
                     "movq (%[reference]), %%mm3\n\t"
                     "movq 1(%[reference]), %%mm4\n\t"
                     "movq %%mm3, %%mm5\n\t"
                     "pxor %%mm4, %%mm5\n\t"
                     "pavgb %%mm4, %%mm3\n\t"
                     "movq %%mm0, %%mm6\n\t"
                     "pxor %%mm3, %%mm6\n\t"
                     "por %%mm5, %%mm2\n\t"
                     "pand %%mm2, %%mm6\n\t"
                     "pand %%mm7, %%mm6\n\t"
                     "pavgb %%mm3, %%mm0\n\t"
                     "psubb %%mm6, %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "movq %%mm3, %%mm0\n\t"
                     "movq %%mm5, %%mm2\n\t"
                     "add %[pitch], %[reference]\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [reference] "+r"(reference), [rows] "+r"(rows)
                     : [pitch] "r"(pitch), [lowBits] "m"(LOW_BITS)
                     : "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7", "memory", "cc");
    }
}

template <bool Average, bool HalfRight, bool HalfDown>
void PredictColumn(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    if constexpr (HalfRight && HalfDown)
        PredictColumnRightDown<Average>(destination, reference, pitch, rows);
    else if constexpr (HalfRight)
        PredictColumnRight<Average>(destination, reference, pitch, rows);
    else if constexpr (HalfDown)
        PredictColumnDown<Average>(destination, reference, pitch, rows);
    else
        PredictColumnFull<Average>(destination, reference, pitch, rows);
}

template <int Width, bool Average, bool HalfRight, bool HalfDown>
void Predict(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    for (int column = 0; column < Width; column += 8)
        PredictColumn<Average, HalfRight, HalfDown>(destination + column, reference + column, pitch, rows);
}

template <int Width>
constexpr std::array<PictureOperations::Predict, 8> PREDICTIONS = {
    Predict<Width, false, false, false>, Predict<Width, false, false, true>, Predict<Width, false, true, false>, Predict<Width, false, true, true>,
    Predict<Width, true, false, false>,  Predict<Width, true, false, true>,  Predict<Width, true, true, false>,  Predict<Width, true, true, true>,
};

// --- Blocks

// packuswb clamps the 16-bit values to 0 to 255 as it packs them into bytes.
void PutBlock(const int16_t *block, uint8_t *destination, ptrdiff_t pitch)
{
    int rows = 8;
    asm volatile("1:\n\t"
                 "movq (%[block]), %%mm0\n\t"
                 "packuswb 8(%[block]), %%mm0\n\t"
                 "movq %%mm0, (%[destination])\n\t"
                 "add $16, %[block]\n\t"
                 "add %[pitch], %[destination]\n\t"
                 "dec %[rows]\n\t"
                 "jnz 1b\n\t"
                 : [destination] "+r"(destination), [block] "+r"(block), [rows] "+r"(rows)
                 : [pitch] "r"(pitch)
                 : "mm0", "memory", "cc");
}

// The pixels widened to 16 bits (punpck with zero), the values added with signed saturation (paddsw: a sum beyond 16
// bits is beyond 0 to 255 anyway), packed back with the clamp.
void AddBlock(const int16_t *block, uint8_t *destination, ptrdiff_t pitch)
{
    int rows = 8;
    asm volatile("pxor %%mm7, %%mm7\n\t"
                 "1:\n\t"
                 "movq (%[destination]), %%mm0\n\t"
                 "movq %%mm0, %%mm1\n\t"
                 "punpcklbw %%mm7, %%mm0\n\t"
                 "punpckhbw %%mm7, %%mm1\n\t"
                 "paddsw (%[block]), %%mm0\n\t"
                 "paddsw 8(%[block]), %%mm1\n\t"
                 "packuswb %%mm1, %%mm0\n\t"
                 "movq %%mm0, (%[destination])\n\t"
                 "add $16, %[block]\n\t"
                 "add %[pitch], %[destination]\n\t"
                 "dec %[rows]\n\t"
                 "jnz 1b\n\t"
                 : [destination] "+r"(destination), [block] "+r"(block), [rows] "+r"(rows)
                 : [pitch] "r"(pitch)
                 : "mm0", "mm1", "mm7", "memory", "cc");
}

void PutConstant(int value, uint8_t *destination, ptrdiff_t pitch)
{
    const uint32_t clamped = static_cast<uint32_t>(value < 0 ? 0 : (value > 255 ? 255 : value));
    const uint32_t pattern = clamped * 0x01010101u;
    for (int row = 0; row < 8; row++) {
        std::memcpy(destination, &pattern, sizeof(pattern));
        std::memcpy(destination + 4, &pattern, sizeof(pattern));
        destination += pitch;
    }
}

// A value of 255 or more (or -255 or less) clamps every pixel to 255 (or 0); a smaller one is added (paddusb) or
// subtracted (psubusb) with unsigned saturation, which is the clamp.
void AddConstant(int value, uint8_t *destination, ptrdiff_t pitch)
{
    if (value >= 255 || value <= -255) {
        PutConstant(value, destination, pitch);
        return;
    }
    const uint32_t pattern = static_cast<uint32_t>(value < 0 ? -value : value) * 0x01010101u;
    int rows = 8;
    if (value >= 0) {
        asm volatile("movd %[pattern], %%mm1\n\t"
                     "punpckldq %%mm1, %%mm1\n\t"
                     "1:\n\t"
                     "movq (%[destination]), %%mm0\n\t"
                     "paddusb %%mm1, %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [rows] "+r"(rows)
                     : [pitch] "r"(pitch), [pattern] "r"(pattern)
                     : "mm0", "mm1", "memory", "cc");
    } else {
        asm volatile("movd %[pattern], %%mm1\n\t"
                     "punpckldq %%mm1, %%mm1\n\t"
                     "1:\n\t"
                     "movq (%[destination]), %%mm0\n\t"
                     "psubusb %%mm1, %%mm0\n\t"
                     "movq %%mm0, (%[destination])\n\t"
                     "add %[pitch], %[destination]\n\t"
                     "dec %[rows]\n\t"
                     "jnz 1b\n\t"
                     : [destination] "+r"(destination), [rows] "+r"(rows)
                     : [pitch] "r"(pitch), [pattern] "r"(pattern)
                     : "mm0", "mm1", "memory", "cc");
    }
}

// --- MPEG-2's inverse transform (accurate_inverse_transform.h)
//
// The row pass makes a row's eight values from its even coefficients' sums E (0, 2, 4, 6) and odd ones' O (1, 3, 5,
// 7) at places 0 to 3: places 0 to 3 are E + O, places 7 to 4 are E - O (the basis functions are even or odd about the
// middle). pshufw spreads a row's coefficients as pairs (0, 2, 0, 2), (1, 3, 1, 3), ..., each pmaddwd multiplies one
// pair by two places' constants and adds them: two sums.
//
// The column pass interleaves the rows' values in pairs of rows (punpcklwd, punpckhwd): (0, 2), (4, 6), (1, 3),
// (5, 7), each pmaddwd multiplying a pair by two rows' constants for two columns, and output rows y and 7 - y are E + O
// and E - O again. Its loop makes rows y and 7 - y for y = 0 to 3, all eight columns, and writes them to the picture
// (packuswb clamps to 0 to 255), adds them to the picture's pixels (paddsw, then packuswb) or stores them. Blocks whose
// rows 4 to 7 are zero leave out the pairs (4, 6) and (5, 7); blocks with only rows 0 and 1 interleave those two and
// make each output row directly (constants (C0, C1) for row y, (C0, -C1) for row 7 - y).

// The row pass's constants for the pairs as pshufw spreads them, places 0 and 1, then 2 and 3: (0, 2), (4, 6), (1, 3),
// (5, 7); its rounding; and for rows with only coefficients 0 and 1, (C0, C1) of places 0 and 1, 2 and 3, 4 and 5, 6
// and 7.
struct RowPassConstants {
    std::array<std::array<int16_t, 4>, 8> pairs;
    std::array<int32_t, 2> rounding;
    std::array<std::array<int16_t, 4>, 4> firstTwo;
};

constexpr RowPassConstants MakeRowPassConstants()
{
    RowPassConstants constants{};
    const int firstFrequencies[4] = {0, 4, 1, 5};
    for (int pair = 0; pair < 4; pair++) {
        const int first = firstFrequencies[pair];
        for (int half = 0; half < 2; half++) {
            const int place = half * 2;
            constants.pairs[static_cast<size_t>(pair * 2 + half)] = {ROW_CONSTANTS[first][place], ROW_CONSTANTS[first + 2][place],
                                                                     ROW_CONSTANTS[first][place + 1], ROW_CONSTANTS[first + 2][place + 1]};
        }
    }
    constants.rounding = {ROW_ROUNDING, ROW_ROUNDING};
    for (int place = 0; place < 8; place += 2) {
        constants.firstTwo[static_cast<size_t>(place / 2)] = {ROW_CONSTANTS[0][place], ROW_CONSTANTS[1][place], ROW_CONSTANTS[0][place + 1],
                                                              ROW_CONSTANTS[1][place + 1]};
    }
    return constants;
}

alignas(8) constexpr RowPassConstants ROW_PASS = MakeRowPassConstants();
static_assert(offsetof(RowPassConstants, rounding) == 64 && offsetof(RowPassConstants, firstTwo) == 72, "the row pass reads its constants at these offsets");

// One step of the column pass's loop (output rows y and 7 - y): the constants for the pairs of rows, then the
// corrections (with the rounding) of row y and of row 7 - y. With all rows (or rows 0 to 3), the constants of pairs
// (0, 2), (4, 6), (1, 3), (5, 7), each twice (two columns); with rows 0 and 1, (C0, C1) twice for row y and (C0, -C1)
// twice for row 7 - y.
template <int Pairs>
struct ColumnStep {
    std::array<std::array<int16_t, 4>, Pairs> constants;
    std::array<int32_t, 8> upperCorrections;
    std::array<int32_t, 8> lowerCorrections;
};

constexpr std::array<std::array<ColumnStep<4>, 4>, 3> MakeFourPairSteps()
{
    std::array<std::array<ColumnStep<4>, 4>, 3> steps{};
    const int firstFrequencies[4] = {0, 4, 1, 5};
    for (size_t correction = 0; correction < 3; correction++) {
        for (int row = 0; row < 4; row++) {
            ColumnStep<4> &step = steps[correction][static_cast<size_t>(row)];
            for (int pair = 0; pair < 4; pair++) {
                const int16_t first = COLUMN_CONSTANTS[firstFrequencies[pair]][row];
                const int16_t second = COLUMN_CONSTANTS[firstFrequencies[pair] + 2][row];
                step.constants[static_cast<size_t>(pair)] = {first, second, first, second};
            }
            for (int column = 0; column < 8; column++) {
                step.upperCorrections[static_cast<size_t>(column)] = CORRECTIONS[correction][static_cast<size_t>(row * 8 + column)];
                step.lowerCorrections[static_cast<size_t>(column)] = CORRECTIONS[correction][static_cast<size_t>((7 - row) * 8 + column)];
            }
        }
    }
    return steps;
}

constexpr std::array<std::array<ColumnStep<2>, 4>, 3> MakeTwoRowSteps()
{
    std::array<std::array<ColumnStep<2>, 4>, 3> steps{};
    for (size_t correction = 0; correction < 3; correction++) {
        for (int row = 0; row < 4; row++) {
            ColumnStep<2> &step = steps[correction][static_cast<size_t>(row)];
            const int16_t first = COLUMN_CONSTANTS[0][row];
            const int16_t second = COLUMN_CONSTANTS[1][row];
            step.constants[0] = {first, second, first, second};
            step.constants[1] = {first, static_cast<int16_t>(-second), first, static_cast<int16_t>(-second)};
            for (int column = 0; column < 8; column++) {
                step.upperCorrections[static_cast<size_t>(column)] = CORRECTIONS[correction][static_cast<size_t>(row * 8 + column)];
                step.lowerCorrections[static_cast<size_t>(column)] = CORRECTIONS[correction][static_cast<size_t>((7 - row) * 8 + column)];
            }
        }
    }
    return steps;
}

// By correction + 1, then output row y.
alignas(8) constexpr std::array<std::array<ColumnStep<4>, 4>, 3> FOUR_PAIR_STEPS = MakeFourPairSteps();
alignas(8) constexpr std::array<std::array<ColumnStep<2>, 4>, 3> TWO_ROW_STEPS = MakeTwoRowSteps();
static_assert(sizeof(ColumnStep<4>) == 96 && sizeof(ColumnStep<2>) == 80, "the column pass's loop steps by these sizes");

// The coefficients of a row the row pass reads: those not read are zero.
enum class RowCoefficients : uint8_t { ALL, FIRST_FOUR, FIRST_TWO };

// One row of coefficients into one row of the row pass's values.
template <RowCoefficients Columns>
void RowPass(const int16_t *line, int16_t *output)
{
    if constexpr (Columns == RowCoefficients::FIRST_TWO) {
        asm volatile("movq (%[line]), %%mm0\n\t"
                     "pshufw $0x44, %%mm0, %%mm0\n\t"
                     "movq %%mm0, %%mm1\n\t"
                     "movq %%mm0, %%mm2\n\t"
                     "movq %%mm0, %%mm3\n\t"
                     "pmaddwd 72(%[constants]), %%mm0\n\t"
                     "pmaddwd 80(%[constants]), %%mm1\n\t"
                     "pmaddwd 88(%[constants]), %%mm2\n\t"
                     "pmaddwd 96(%[constants]), %%mm3\n\t"
                     "paddd 64(%[constants]), %%mm0\n\t"
                     "paddd 64(%[constants]), %%mm1\n\t"
                     "paddd 64(%[constants]), %%mm2\n\t"
                     "paddd 64(%[constants]), %%mm3\n\t"
                     "psrad $12, %%mm0\n\t"
                     "psrad $12, %%mm1\n\t"
                     "psrad $12, %%mm2\n\t"
                     "psrad $12, %%mm3\n\t"
                     "packssdw %%mm1, %%mm0\n\t"
                     "packssdw %%mm3, %%mm2\n\t"
                     "movq %%mm0, (%[output])\n\t"
                     "movq %%mm2, 8(%[output])\n\t"
                     :
                     : [line] "r"(line), [output] "r"(output), [constants] "r"(&ROW_PASS)
                     : "mm0", "mm1", "mm2", "mm3", "memory");
    } else if constexpr (Columns == RowCoefficients::FIRST_FOUR) {
        asm volatile("movq (%[line]), %%mm0\n\t"
                     "pshufw $0x88, %%mm0, %%mm2\n\t"
                     "pshufw $0xDD, %%mm0, %%mm0\n\t"
                     "movq %%mm2, %%mm4\n\t"
                     "pmaddwd (%[constants]), %%mm2\n\t"
                     "pmaddwd 8(%[constants]), %%mm4\n\t"
                     "movq %%mm0, %%mm6\n\t"
                     "pmaddwd 32(%[constants]), %%mm0\n\t"
                     "pmaddwd 40(%[constants]), %%mm6\n\t"
                     "paddd 64(%[constants]), %%mm2\n\t"
                     "paddd 64(%[constants]), %%mm4\n\t"
                     "movq %%mm2, %%mm1\n\t"
                     "paddd %%mm0, %%mm2\n\t"
                     "psubd %%mm0, %%mm1\n\t"
                     "movq %%mm4, %%mm7\n\t"
                     "paddd %%mm6, %%mm4\n\t"
                     "psubd %%mm6, %%mm7\n\t"
                     "psrad $12, %%mm2\n\t"
                     "psrad $12, %%mm1\n\t"
                     "psrad $12, %%mm4\n\t"
                     "psrad $12, %%mm7\n\t"
                     "packssdw %%mm4, %%mm2\n\t"
                     "packssdw %%mm1, %%mm7\n\t"
                     "pshufw $0xB1, %%mm7, %%mm7\n\t"
                     "movq %%mm2, (%[output])\n\t"
                     "movq %%mm7, 8(%[output])\n\t"
                     :
                     : [line] "r"(line), [output] "r"(output), [constants] "r"(&ROW_PASS)
                     : "mm0", "mm1", "mm2", "mm4", "mm6", "mm7", "memory");
    } else {
        asm volatile("movq (%[line]), %%mm0\n\t"
                     "movq 8(%[line]), %%mm1\n\t"
                     "pshufw $0x88, %%mm0, %%mm2\n\t"
                     "pshufw $0xDD, %%mm0, %%mm0\n\t"
                     "pshufw $0x88, %%mm1, %%mm3\n\t"
                     "pshufw $0xDD, %%mm1, %%mm1\n\t"
                     "movq %%mm2, %%mm4\n\t"
                     "pmaddwd (%[constants]), %%mm2\n\t"
                     "pmaddwd 8(%[constants]), %%mm4\n\t"
                     "movq %%mm3, %%mm5\n\t"
                     "pmaddwd 16(%[constants]), %%mm3\n\t"
                     "pmaddwd 24(%[constants]), %%mm5\n\t"
                     "paddd %%mm3, %%mm2\n\t"
                     "paddd %%mm5, %%mm4\n\t"
                     "movq %%mm0, %%mm6\n\t"
                     "pmaddwd 32(%[constants]), %%mm0\n\t"
                     "pmaddwd 40(%[constants]), %%mm6\n\t"
                     "movq %%mm1, %%mm7\n\t"
                     "pmaddwd 48(%[constants]), %%mm1\n\t"
                     "pmaddwd 56(%[constants]), %%mm7\n\t"
                     "paddd %%mm1, %%mm0\n\t"
                     "paddd %%mm7, %%mm6\n\t"
                     "paddd 64(%[constants]), %%mm2\n\t"
                     "paddd 64(%[constants]), %%mm4\n\t"
                     "movq %%mm2, %%mm1\n\t"
                     "paddd %%mm0, %%mm2\n\t"
                     "psubd %%mm0, %%mm1\n\t"
                     "movq %%mm4, %%mm7\n\t"
                     "paddd %%mm6, %%mm4\n\t"
                     "psubd %%mm6, %%mm7\n\t"
                     "psrad $12, %%mm2\n\t"
                     "psrad $12, %%mm1\n\t"
                     "psrad $12, %%mm4\n\t"
                     "psrad $12, %%mm7\n\t"
                     "packssdw %%mm4, %%mm2\n\t"
                     "packssdw %%mm1, %%mm7\n\t"
                     "pshufw $0xB1, %%mm7, %%mm7\n\t"
                     "movq %%mm2, (%[output])\n\t"
                     "movq %%mm7, 8(%[output])\n\t"
                     :
                     : [line] "r"(line), [output] "r"(output), [constants] "r"(&ROW_PASS)
                     : "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7", "memory");
    }
}

void ZeroRow(int16_t *output)
{
    asm volatile("pxor %%mm0, %%mm0\n\t"
                 "movq %%mm0, (%[output])\n\t"
                 "movq %%mm0, 8(%[output])\n\t"
                 :
                 : [output] "r"(output)
                 : "mm0", "memory");
}

// The column pass's assembly, put together from these pieces (string literals only the preprocessor can join; they are
// undefined after the section). %[rows] is the row pass's values, %[pairs] the interleaved pairs, %[step] the loop's
// ColumnStep, %[upper] and %[lower] the output rows y and 7 - y, %[pitch] the distance between output rows.

// Rows first and second of the four columns at column (bytes) interleaved into pairs: columns 0 and 1 at to, 2 and 3 at
// to + 8.
#define XODK_INTERLEAVE(first, second, to) \
    "movq " #first "(%[rows]), %%mm0\n\t" \
    "movq %%mm0, %%mm1\n\t" \
    "punpcklwd " #second "(%[rows]), %%mm0\n\t" \
    "punpckhwd " #second "(%[rows]), %%mm1\n\t" \
    "movq %%mm0, " #to "(%[pairs])\n\t" \
    "movq %%mm1, " #to "+8(%[pairs])\n\t"

// Two columns of rows y (into sum) and 7 - y (into difference), from the pairs (0, 2), (4, 6), (1, 3), (5, 7) at
// pairs02 to pairs57 and the corrections at upper and lower; first and second are spare registers.
#define XODK_FOUR_PAIR_COLUMNS(pairs02, pairs46, pairs13, pairs57, upper, lower, sum, difference, first, second) \
    "movq " #pairs02 "(%[pairs]), %%" #sum "\n\t" \
    "pmaddwd (%[step]), %%" #sum "\n\t" \
    "movq " #pairs46 "(%[pairs]), %%" #difference "\n\t" \
    "pmaddwd 8(%[step]), %%" #difference "\n\t" \
    "movq " #pairs13 "(%[pairs]), %%" #first "\n\t" \
    "pmaddwd 16(%[step]), %%" #first "\n\t" \
    "movq " #pairs57 "(%[pairs]), %%" #second "\n\t" \
    "pmaddwd 24(%[step]), %%" #second "\n\t" \
    "paddd %%" #difference ", %%" #sum "\n\t" \
    "paddd %%" #second ", %%" #first "\n\t" \
    "movq %%" #sum ", %%" #difference "\n\t" \
    "paddd %%" #first ", %%" #sum "\n\t" \
    "psubd %%" #first ", %%" #difference "\n\t" \
    "paddd " #upper "(%[step]), %%" #sum "\n\t" \
    "paddd " #lower "(%[step]), %%" #difference "\n\t" \
    "psrad $19, %%" #sum "\n\t" \
    "psrad $19, %%" #difference "\n\t"

// The same with pairs (0, 2) and (1, 3) only.
#define XODK_TWO_PAIR_COLUMNS(pairs02, pairs13, upper, lower, sum, difference, first) \
    "movq " #pairs02 "(%[pairs]), %%" #sum "\n\t" \
    "pmaddwd (%[step]), %%" #sum "\n\t" \
    "movq " #pairs13 "(%[pairs]), %%" #first "\n\t" \
    "pmaddwd 16(%[step]), %%" #first "\n\t" \
    "movq %%" #sum ", %%" #difference "\n\t" \
    "paddd %%" #first ", %%" #sum "\n\t" \
    "psubd %%" #first ", %%" #difference "\n\t" \
    "paddd " #upper "(%[step]), %%" #sum "\n\t" \
    "paddd " #lower "(%[step]), %%" #difference "\n\t" \
    "psrad $19, %%" #sum "\n\t" \
    "psrad $19, %%" #difference "\n\t"

// The same from the pair (0, 1) at pairs01: each output row straight from its constants.
#define XODK_TWO_ROW_COLUMNS(pairs01, upper, lower, sum, difference) \
    "movq " #pairs01 "(%[pairs]), %%" #sum "\n\t" \
    "movq %%" #sum ", %%" #difference "\n\t" \
    "pmaddwd (%[step]), %%" #sum "\n\t" \
    "pmaddwd 8(%[step]), %%" #difference "\n\t" \
    "paddd " #upper "(%[step]), %%" #sum "\n\t" \
    "paddd " #lower "(%[step]), %%" #difference "\n\t" \
    "psrad $19, %%" #sum "\n\t" \
    "psrad $19, %%" #difference "\n\t"

// Rows y (mm0 columns 0 to 3, mm2 4 to 7) and 7 - y (mm1, mm3) written, added or stored, then the next step.
#define XODK_PUT_ROWS \
    "packuswb %%mm2, %%mm0\n\t" \
    "packuswb %%mm3, %%mm1\n\t" \
    "movq %%mm0, (%[upper])\n\t" \
    "movq %%mm1, (%[lower])\n\t"
#define XODK_ADD_ROWS \
    "pxor %%mm7, %%mm7\n\t" \
    "movq (%[upper]), %%mm4\n\t" \
    "movq (%[lower]), %%mm6\n\t" \
    "movq %%mm4, %%mm5\n\t" \
    "punpcklbw %%mm7, %%mm4\n\t" \
    "punpckhbw %%mm7, %%mm5\n\t" \
    "paddsw %%mm0, %%mm4\n\t" \
    "paddsw %%mm2, %%mm5\n\t" \
    "movq %%mm6, %%mm0\n\t" \
    "punpcklbw %%mm7, %%mm6\n\t" \
    "punpckhbw %%mm7, %%mm0\n\t" \
    "paddsw %%mm1, %%mm6\n\t" \
    "paddsw %%mm3, %%mm0\n\t" \
    "packuswb %%mm5, %%mm4\n\t" \
    "packuswb %%mm0, %%mm6\n\t" \
    "movq %%mm4, (%[upper])\n\t" \
    "movq %%mm6, (%[lower])\n\t"
#define XODK_STORE_ROWS \
    "movq %%mm0, (%[upper])\n\t" \
    "movq %%mm2, 8(%[upper])\n\t" \
    "movq %%mm1, (%[lower])\n\t" \
    "movq %%mm3, 8(%[lower])\n\t"
#define XODK_NEXT_STEP(size) \
    "add $" #size ", %[step]\n\t" \
    "add %[pitch], %[upper]\n\t" \
    "sub %[pitch], %[lower]\n\t" \
    "cmp %[end], %[step]\n\t" \
    "jne 1b\n\t"

// The interleaving and the loop over the steps, for each kind of block (pairs (0, 2), (4, 6), (1, 3), (5, 7) for each
// group of four columns, 64 bytes apart; (0, 2) and (1, 3) the same; (0, 1) 16 bytes apart) and output.
#define XODK_FOUR_PAIR_PASS(output) \
    XODK_INTERLEAVE(0, 32, 0) XODK_INTERLEAVE(64, 96, 16) XODK_INTERLEAVE(16, 48, 32) XODK_INTERLEAVE(80, 112, 48) XODK_INTERLEAVE(8, 40, 64) \
    XODK_INTERLEAVE(72, 104, 80) XODK_INTERLEAVE(24, 56, 96) XODK_INTERLEAVE(88, 120, 112) "1:\n\t" \
    XODK_FOUR_PAIR_COLUMNS(0, 16, 32, 48, 32, 64, mm0, mm1, mm2, mm3) XODK_FOUR_PAIR_COLUMNS(8, 24, 40, 56, 40, 72, mm2, mm3, mm4, mm5) \
    "packssdw %%mm2, %%mm0\n\t" \
    "packssdw %%mm3, %%mm1\n\t" \
    XODK_FOUR_PAIR_COLUMNS(64, 80, 96, 112, 48, 80, mm2, mm3, mm4, mm5) XODK_FOUR_PAIR_COLUMNS(72, 88, 104, 120, 56, 88, mm4, mm5, mm6, mm7) \
    "packssdw %%mm4, %%mm2\n\t" \
    "packssdw %%mm5, %%mm3\n\t" output XODK_NEXT_STEP(96)
#define XODK_TWO_PAIR_PASS(output) \
    XODK_INTERLEAVE(0, 32, 0) XODK_INTERLEAVE(16, 48, 32) XODK_INTERLEAVE(8, 40, 64) XODK_INTERLEAVE(24, 56, 96) "1:\n\t" \
    XODK_TWO_PAIR_COLUMNS(0, 32, 32, 64, mm0, mm1, mm2) XODK_TWO_PAIR_COLUMNS(8, 40, 40, 72, mm2, mm3, mm4) \
    "packssdw %%mm2, %%mm0\n\t" \
    "packssdw %%mm3, %%mm1\n\t" \
    XODK_TWO_PAIR_COLUMNS(64, 96, 48, 80, mm2, mm3, mm4) XODK_TWO_PAIR_COLUMNS(72, 104, 56, 88, mm4, mm5, mm6) \
    "packssdw %%mm4, %%mm2\n\t" \
    "packssdw %%mm5, %%mm3\n\t" output XODK_NEXT_STEP(96)
#define XODK_TWO_ROW_PASS(output) \
    XODK_INTERLEAVE(0, 16, 0) XODK_INTERLEAVE(8, 24, 16) "1:\n\t" \
    XODK_TWO_ROW_COLUMNS(0, 16, 48, mm0, mm1) XODK_TWO_ROW_COLUMNS(8, 24, 56, mm2, mm3) \
    "packssdw %%mm2, %%mm0\n\t" \
    "packssdw %%mm3, %%mm1\n\t" \
    XODK_TWO_ROW_COLUMNS(16, 32, 64, mm2, mm3) XODK_TWO_ROW_COLUMNS(24, 40, 72, mm4, mm5) \
    "packssdw %%mm4, %%mm2\n\t" \
    "packssdw %%mm5, %%mm3\n\t" output XODK_NEXT_STEP(80)

// The operands every pass takes.
#define XODK_COLUMN_PASS_OPERANDS \
    : [step] "+r"(step), [upper] "+r"(upper), [lower] "+r"(lower) \
    : [rows] "r"(intermediate), [pairs] "r"(pairs), [pitch] "r"(pitch), [end] "rm"(end) \
    : "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7", "memory", "cc"

// How a block's output goes: written to the picture, added to it, or stored as 16-bit values.
enum class TransformOutput : uint8_t { PUT, ADD, STORE };

// The column pass over the row pass's values (intermediate, 16 bytes a row) of a block whose rows the kind says, into
// the eight rows of destination (pitch bytes apart).
enum class TransformRows : uint8_t { ALL, FIRST_FOUR, FIRST_TWO };

template <TransformRows Rows, TransformOutput Output>
void ColumnPass(const int16_t *intermediate, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    alignas(8) int16_t pairs[64];
    uint8_t *upper = destination;
    uint8_t *lower = destination + 7 * pitch;
    const size_t table = static_cast<size_t>(correction + 1);
    if constexpr (Rows == TransformRows::FIRST_TWO) {
        const ColumnStep<2> *step = TWO_ROW_STEPS[table].data();
        const ColumnStep<2> *end = step + 4;
        if constexpr (Output == TransformOutput::PUT)
            asm volatile(XODK_TWO_ROW_PASS(XODK_PUT_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else if constexpr (Output == TransformOutput::ADD)
            asm volatile(XODK_TWO_ROW_PASS(XODK_ADD_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else
            asm volatile(XODK_TWO_ROW_PASS(XODK_STORE_ROWS) XODK_COLUMN_PASS_OPERANDS);
    } else {
        const ColumnStep<4> *step = FOUR_PAIR_STEPS[table].data();
        const ColumnStep<4> *end = step + 4;
        if constexpr (Rows == TransformRows::ALL && Output == TransformOutput::PUT)
            asm volatile(XODK_FOUR_PAIR_PASS(XODK_PUT_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else if constexpr (Rows == TransformRows::ALL && Output == TransformOutput::ADD)
            asm volatile(XODK_FOUR_PAIR_PASS(XODK_ADD_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else if constexpr (Rows == TransformRows::ALL)
            asm volatile(XODK_FOUR_PAIR_PASS(XODK_STORE_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else if constexpr (Output == TransformOutput::PUT)
            asm volatile(XODK_TWO_PAIR_PASS(XODK_PUT_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else if constexpr (Output == TransformOutput::ADD)
            asm volatile(XODK_TWO_PAIR_PASS(XODK_ADD_ROWS) XODK_COLUMN_PASS_OPERANDS);
        else
            asm volatile(XODK_TWO_PAIR_PASS(XODK_STORE_ROWS) XODK_COLUMN_PASS_OPERANDS);
    }
}

#undef XODK_INTERLEAVE
#undef XODK_FOUR_PAIR_COLUMNS
#undef XODK_TWO_PAIR_COLUMNS
#undef XODK_TWO_ROW_COLUMNS
#undef XODK_PUT_ROWS
#undef XODK_ADD_ROWS
#undef XODK_STORE_ROWS
#undef XODK_NEXT_STEP
#undef XODK_FOUR_PAIR_PASS
#undef XODK_TWO_PAIR_PASS
#undef XODK_TWO_ROW_PASS
#undef XODK_COLUMN_PASS_OPERANDS

// The row pass over the rows the kind needs (the others in rows are zero), then the column pass.
template <TransformRows Rows, RowCoefficients Columns, TransformOutput Output>
void TransformBlock(const int16_t *coefficients, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    alignas(8) int16_t intermediate[64];
    constexpr int ROWS = Rows == TransformRows::ALL ? 8 : (Rows == TransformRows::FIRST_FOUR ? 4 : 2);
    for (int row = 0; row < ROWS; row++) {
        if ((rows & (1u << row)) != 0)
            RowPass<Columns>(coefficients + row * 8, intermediate + row * 8);
        else
            ZeroRow(intermediate + row * 8);
    }
    ColumnPass<Rows, Output>(intermediate, correction, destination, pitch);
}

template <TransformRows Rows, TransformOutput Output>
void TransformBlockColumns(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    if ((columns & 0xFC) == 0)
        TransformBlock<Rows, RowCoefficients::FIRST_TWO, Output>(coefficients, rows, correction, destination, pitch);
    else if ((columns & 0xF0) == 0)
        TransformBlock<Rows, RowCoefficients::FIRST_FOUR, Output>(coefficients, rows, correction, destination, pitch);
    else
        TransformBlock<Rows, RowCoefficients::ALL, Output>(coefficients, rows, correction, destination, pitch);
}

template <TransformOutput Output>
void TransformAndOutput(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    if ((rows & 0xF0) != 0)
        TransformBlockColumns<TransformRows::ALL, Output>(coefficients, columns, rows, correction, destination, pitch);
    else if ((rows & 0x0C) != 0)
        TransformBlockColumns<TransformRows::FIRST_FOUR, Output>(coefficients, columns, rows, correction, destination, pitch);
    else
        TransformBlockColumns<TransformRows::FIRST_TWO, Output>(coefficients, columns, rows, correction, destination, pitch);
}

void AccurateTransform(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, int16_t *output)
{
    TransformAndOutput<TransformOutput::STORE>(coefficients, columns, rows, correction, reinterpret_cast<uint8_t *>(output), 16);
}

void AccuratePut(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    TransformAndOutput<TransformOutput::PUT>(coefficients, columns, rows, correction, destination, pitch);
}

void AccurateAdd(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    TransformAndOutput<TransformOutput::ADD>(coefficients, columns, rows, correction, destination, pitch);
}

// --- Copies, prefetching

// movntq stores 8 bytes past the caches, gathered into the write-combining buffers and written out a 32-byte line at
// a time; the source rows (just decoded) are in the caches. 64 bytes a step, then 8.
void StreamRows(uint8_t *destination, ptrdiff_t destinationPitch, const uint8_t *source, ptrdiff_t sourcePitch, uint32_t width, uint32_t rows)
{
    for (uint32_t row = 0; row < rows; row++) {
        const uint8_t *from = source;
        uint8_t *to = destination;
        uint32_t blocks = width / 64;
        uint32_t words = (width % 64) / 8;
        if (blocks > 0) {
            asm volatile("1:\n\t"
                         "movq (%[from]), %%mm0\n\t"
                         "movq 8(%[from]), %%mm1\n\t"
                         "movq 16(%[from]), %%mm2\n\t"
                         "movq 24(%[from]), %%mm3\n\t"
                         "movq 32(%[from]), %%mm4\n\t"
                         "movq 40(%[from]), %%mm5\n\t"
                         "movq 48(%[from]), %%mm6\n\t"
                         "movq 56(%[from]), %%mm7\n\t"
                         "movntq %%mm0, (%[to])\n\t"
                         "movntq %%mm1, 8(%[to])\n\t"
                         "movntq %%mm2, 16(%[to])\n\t"
                         "movntq %%mm3, 24(%[to])\n\t"
                         "movntq %%mm4, 32(%[to])\n\t"
                         "movntq %%mm5, 40(%[to])\n\t"
                         "movntq %%mm6, 48(%[to])\n\t"
                         "movntq %%mm7, 56(%[to])\n\t"
                         "add $64, %[from]\n\t"
                         "add $64, %[to]\n\t"
                         "dec %[blocks]\n\t"
                         "jnz 1b\n\t"
                         : [from] "+r"(from), [to] "+r"(to), [blocks] "+r"(blocks)
                         :
                         : "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7", "memory", "cc");
        }
        if (words > 0) {
            asm volatile("1:\n\t"
                         "movq (%[from]), %%mm0\n\t"
                         "movntq %%mm0, (%[to])\n\t"
                         "add $8, %[from]\n\t"
                         "add $8, %[to]\n\t"
                         "dec %[words]\n\t"
                         "jnz 1b\n\t"
                         : [from] "+r"(from), [to] "+r"(to), [words] "+r"(words)
                         :
                         : "mm0", "memory", "cc");
        }
        destination += destinationPitch;
        source += sourcePitch;
    }
}

// sfence: the non-temporal stores before it are visible to the GPU (and in order) before any store after it.
void FinishStreaming()
{
    asm volatile("sfence" ::: "memory");
}

// prefetcht0 of the two lines a row's 17 bytes (a block and the half-pixel's extra column) can touch.
void PrefetchRows(const uint8_t *bytes, ptrdiff_t pitch, uint32_t rows)
{
    for (uint32_t row = 0; row < rows; row++) {
        asm volatile("prefetcht0 (%[row])\n\t"
                     "prefetcht0 16(%[row])\n\t"
                     :
                     : [row] "r"(bytes));
        bytes += pitch;
    }
}

void FinishSIMD()
{
    asm volatile("emms" ::: "memory");
}

const PictureOperations OPERATIONS = {
    .predictLuma = PREDICTIONS<16>,
    .predictChroma = PREDICTIONS<8>,
    .putBlock = PutBlock,
    .addBlock = AddBlock,
    .putConstant = PutConstant,
    .addConstant = AddConstant,
    .accurateTransform = AccurateTransform,
    .putAccurateTransform = AccuratePut,
    .addAccurateTransform = AccurateAdd,
    .streamRows = StreamRows,
    .finishStreaming = FinishStreaming,
    .prefetchRows = PrefetchRows,
    .finishSIMD = FinishSIMD,
    .name = "MMX and SSE",
};

}  // namespace

const PictureOperations *const SIMD_PICTURE_OPERATIONS = &OPERATIONS;

}  // namespace xodk::media::video

#else

namespace xodk::media::video {

const PictureOperations *const SIMD_PICTURE_OPERATIONS = nullptr;

}  // namespace xodk::media::video

#endif
