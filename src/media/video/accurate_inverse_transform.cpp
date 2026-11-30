// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The inverse DCT MPEG-2 decodes with (accurate_inverse_transform.h): accurate to IEEE Std 1180-1990, as ISO/IEC
// 13818-2 Annex A requires (pl_mpeg's scaled transform, which MPEG-1 keeps for its pictures to be pl_mpeg's, is not:
// its errors would add up along MPEG-2's long chains of predicted pictures, which its mismatch control expects an
// accurate transform for). tests/video_decoder_host measures it against the transform worked out in floating point, as
// IEEE 1180 does.
//
//   - The fixed-point transform in portable C++: the header's two matrix products, over the rows that are not zero.
//   - The 64-bit transform for wide blocks: each pass the 8-point factorisation of Loeffler, Ligtenberg and Moschytz
//     ("Practical fast 1-D DCT algorithms with 11 multiplications", ICASSP 1989), run backwards: an even part
//     (coefficients 0, 2, 4, 6) with one rotation and an odd part (1, 3, 5, 7) with three, as 12 multiplications by
//     constants in 13 fractional bits. A pass gives sqrt(8) times the one-dimensional inverse DCT; the column pass
//     keeps 2 more bits than it is given, the row pass (in 64 bits, so that any coefficients give the transform's
//     value, saturated after it) removes them and the factor of 8, rounding to the nearest.
//   - The choice between them, and of coefficient 63's correction.

#include "media/video/accurate_inverse_transform.h"

#include <algorithm>
#include <cstdlib>

namespace xodk::media::video {

namespace {

int16_t Saturate(int64_t value)
{
    return static_cast<int16_t>(std::clamp<int64_t>(value, -32768, 32767));
}

}  // namespace

// --- The fixed-point transform

namespace {

// The ranges the header's file comment works out. The row pass's largest value: a row's magnitudes all on the largest
// constant (one more for the rounding of a negative sum).
constexpr int64_t LargestIntermediate()
{
    int64_t largestConstant = 0;
    for (const auto &constants : ROW_CONSTANTS) {
        for (int16_t constant : constants)
            largestConstant = std::max<int64_t>(largestConstant, constant < 0 ? -constant : constant);
    }
    return ((WIDE_ROW_SUM * largestConstant + ROW_ROUNDING) >> ROW_SHIFT) + 1;
}

// The column pass's largest sum: that value on every constant of a place, and the largest correction (MMX's partial
// sums, of some of the terms, are smaller).
constexpr int64_t LargestColumnSum()
{
    int64_t largest = 0;
    for (int place = 0; place < 8; place++) {
        int64_t sum = 0;
        for (int frequency = 0; frequency < 8; frequency++) {
            const int64_t constant = COLUMN_CONSTANTS[frequency][place];
            sum += constant < 0 ? -constant : constant;
        }
        largest = std::max(largest, sum);
    }
    int64_t correction = 0;
    for (const auto &corrections : CORRECTIONS) {
        for (int32_t value : corrections)
            correction = std::max<int64_t>(correction, value < 0 ? -value : value);
    }
    return largest * LargestIntermediate() + correction;
}

static_assert(LargestIntermediate() <= 32767, "the row pass's values must fit 16 bits");
static_assert(LargestColumnSum() < (int64_t{1} << 31), "the column pass's sums must fit 32 bits");

}  // namespace

void FixedPointInverseTransform(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, int16_t *output)
{
    // The row pass over the rows in rows, over the columns in columns; the other rows are zero and left out of the
    // column pass.
    int16_t intermediate[64];
    for (int row = 0; row < 8; row++) {
        if ((rows & (1u << row)) == 0)
            continue;
        const int16_t *line = coefficients + row * 8;
        for (int place = 0; place < 8; place++) {
            int32_t sum = ROW_ROUNDING;
            for (int frequency = 0; frequency < 8; frequency++) {
                if ((columns & (1u << frequency)) != 0)
                    sum += line[frequency] * ROW_CONSTANTS[frequency][place];
            }
            intermediate[row * 8 + place] = Saturate(sum >> ROW_SHIFT);
        }
    }

    const int32_t *corrections = CORRECTIONS[correction + 1].data();
    for (int row = 0; row < 8; row++) {
        for (int place = 0; place < 8; place++) {
            int32_t sum = corrections[row * 8 + place];
            for (int frequency = 0; frequency < 8; frequency++) {
                if ((rows & (1u << frequency)) != 0)
                    sum += intermediate[frequency * 8 + place] * COLUMN_CONSTANTS[frequency][row];
            }
            output[row * 8 + place] = Saturate(sum >> COLUMN_SHIFT);
        }
    }
}

// --- The 64-bit transform

namespace {

// The constants' fractional bits, and the bits the column pass keeps beyond the integers.
constexpr int WIDE_CONSTANT_BITS = 13;
constexpr int WIDE_PRECISION_BITS = 2;

constexpr int64_t WideConstant(double value)
{
    return static_cast<int64_t>(value * (1 << WIDE_CONSTANT_BITS) + 0.5);
}

// The factorisation's constants: sqrt(2) times the cosines and sines of its rotations and their sums and differences.
constexpr int64_t C_0_298631336 = WideConstant(0.298631336);
constexpr int64_t C_0_390180644 = WideConstant(0.390180644);
constexpr int64_t C_0_541196100 = WideConstant(0.541196100);
constexpr int64_t C_0_765366865 = WideConstant(0.765366865);
constexpr int64_t C_0_899976223 = WideConstant(0.899976223);
constexpr int64_t C_1_175875602 = WideConstant(1.175875602);
constexpr int64_t C_1_501321110 = WideConstant(1.501321110);
constexpr int64_t C_1_847759065 = WideConstant(1.847759065);
constexpr int64_t C_1_961570560 = WideConstant(1.961570560);
constexpr int64_t C_2_053119869 = WideConstant(2.053119869);
constexpr int64_t C_2_562915447 = WideConstant(2.562915447);
constexpr int64_t C_3_072711026 = WideConstant(3.072711026);

constexpr int WIDE_COLUMN_SHIFT = WIDE_CONSTANT_BITS - WIDE_PRECISION_BITS;
constexpr int WIDE_ROW_SHIFT = WIDE_CONSTANT_BITS + WIDE_PRECISION_BITS + 3;

// One pass over line[0], line[step], ..., line[7 * step], into output[0], output[outputStep], ...: ShiftBits shifted
// off each result, rounding to the nearest.
template <int ShiftBits, typename Input, typename Output>
void TransformLine(const Input *line, int step, Output *output, int outputStep)
{
    const int64_t value0 = line[0];
    const int64_t value1 = line[step];
    const int64_t value2 = line[2 * step];
    const int64_t value3 = line[3 * step];
    const int64_t value4 = line[4 * step];
    const int64_t value5 = line[5 * step];
    const int64_t value6 = line[6 * step];
    const int64_t value7 = line[7 * step];

    // The even part: coefficients 2 and 6 rotated, 0 and 4 added and subtracted.
    const int64_t rotation = (value2 + value6) * C_0_541196100;
    const int64_t even2 = rotation - value6 * C_1_847759065;
    const int64_t even3 = rotation + value2 * C_0_765366865;
    const int64_t even0 = (value0 + value4) * (1 << WIDE_CONSTANT_BITS);
    const int64_t even1 = (value0 - value4) * (1 << WIDE_CONSTANT_BITS);
    const int64_t sum0 = even0 + even3;
    const int64_t sum3 = even0 - even3;
    const int64_t sum1 = even1 + even2;
    const int64_t sum2 = even1 - even2;

    // The odd part: coefficients 7, 5, 3 and 1 through the three rotations.
    const int64_t pair17 = value7 + value1;
    const int64_t pair53 = value5 + value3;
    const int64_t pair73 = value7 + value3;
    const int64_t pair51 = value5 + value1;
    const int64_t common = (pair73 + pair51) * C_1_175875602;
    const int64_t scaled17 = pair17 * -C_0_899976223;
    const int64_t scaled53 = pair53 * -C_2_562915447;
    const int64_t scaled73 = pair73 * -C_1_961570560 + common;
    const int64_t scaled51 = pair51 * -C_0_390180644 + common;
    const int64_t odd0 = value7 * C_0_298631336 + scaled17 + scaled73;
    const int64_t odd1 = value5 * C_2_053119869 + scaled53 + scaled51;
    const int64_t odd2 = value3 * C_3_072711026 + scaled53 + scaled73;
    const int64_t odd3 = value1 * C_1_501321110 + scaled17 + scaled51;

    const int64_t results[8] = {sum0 + odd3, sum1 + odd2, sum2 + odd1, sum3 + odd0, sum3 - odd0, sum2 - odd1, sum1 - odd2, sum0 - odd3};
    for (int index = 0; index < 8; index++) {
        const int64_t shifted = (results[index] + (int64_t{1} << (ShiftBits - 1))) >> ShiftBits;
        if constexpr (sizeof(Output) == sizeof(int16_t))
            output[index * outputStep] = Saturate(shifted);
        else
            output[index * outputStep] = shifted;
    }
}

void WideInverseTransform(const int16_t *coefficients, int16_t *output)
{
    int64_t intermediate[64];
    for (int column = 0; column < 8; column++)
        TransformLine<WIDE_COLUMN_SHIFT>(coefficients + column, 8, intermediate + column, 8);
    for (int row = 0; row < 8; row++)
        TransformLine<WIDE_ROW_SHIFT>(intermediate + row * 8, 1, output + row * 8, 1);
}

}  // namespace

// --- The choice

namespace {

// Coefficient 63 goes in by its correction (returned) when it is 1 or -1 and the rest of row 7 is zero (as the mask
// says without looking, or as its values say), else in the row pass: rows and columns are set for it.
int ChooseCorrection(const int16_t *coefficients, uint32_t &columns, uint32_t &rows)
{
    const int last = coefficients[63];
    if (last == 0)
        return 0;
    if (last == 1 || last == -1) {
        const bool restOfRowZero = (rows & 0x80) == 0 || std::all_of(coefficients + 56, coefficients + 63, [](int16_t value) {
                                       return value == 0;
                                   });
        if (restOfRowZero) {
            rows &= 0x7F;
            return last;
        }
    }
    rows |= 0x80;
    columns |= 0x80;
    return 0;
}

}  // namespace

void AccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide, int16_t *output)
{
    if (wide) {
        WideInverseTransform(coefficients, output);
        return;
    }
    const int correction = ChooseCorrection(coefficients, columns, rows);
    operations.accurateTransform(coefficients, columns, rows, correction, output);
}

void PutAccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide,
                                 uint8_t *destination, ptrdiff_t pitch)
{
    if (wide) {
        int16_t block[64];
        WideInverseTransform(coefficients, block);
        operations.putBlock(block, destination, pitch);
        return;
    }
    const int correction = ChooseCorrection(coefficients, columns, rows);
    operations.putAccurateTransform(coefficients, columns, rows, correction, destination, pitch);
}

void AddAccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide,
                                 uint8_t *destination, ptrdiff_t pitch)
{
    if (wide) {
        int16_t block[64];
        WideInverseTransform(coefficients, block);
        operations.addBlock(block, destination, pitch);
        return;
    }
    const int correction = ChooseCorrection(coefficients, columns, rows);
    operations.addAccurateTransform(coefficients, columns, rows, correction, destination, pitch);
}

bool IsWide(const int16_t *coefficients)
{
    for (int row = 0; row < 8; row++) {
        int sum = 0;
        for (int column = 0; column < 8; column++)
            sum += std::abs(coefficients[row * 8 + column]);
        if (sum > WIDE_ROW_SUM)
            return true;
    }
    return false;
}

}  // namespace xodk::media::video
