// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: Dominic Szablewski (https://phoboslab.org)
// SPDX-FileCopyrightText: 2026 XODK contributors

// The inverse DCT of an 8 x 8 block (picture_operations.h): pl_mpeg's scaled transform (third_party/pl_mpeg, MIT,
// LICENSES/MIT.txt; its author's copyright above), a pass over the columns and one over the rows, its coefficients
// already multiplied by the scale factors (PREMULTIPLIER in video_code_tables.h) and its products rounded as pl_mpeg
// rounds them. It works in 32 bits throughout: the coefficients take 17 bits, the products 27 and more, which is why
// it is not done with MMX's 16-bit multiplies (they would change its rounding, so the pictures would not be pl_mpeg's).
//
// A column or row of zeros transforms to zeros, a column with only its first value to that value in every row, and a
// row with only its first value to (value + 128) >> 8 in every place: the passes skip what the masks say is zero and
// give exactly what the full transform gives.

#include "media/video/picture_operations.h"

#include <algorithm>

namespace xodk::media::video {

namespace {

// One 8-point pass over the values at line[0], line[step], ..., line[7 * step], into output[0], output[outputStep],
// .... With UpperHalfZero, values 4 to 7 are zero and are not read. Final is the row pass: (value + 128) >> 8, then
// clamped to 16 bits.
template <bool UpperHalfZero, bool Final, typename Output>
inline void TransformLine(const int32_t *line, int step, Output *output, int outputStep)
{
    const int32_t value0 = line[0];
    const int32_t value1 = line[step];
    const int32_t value2 = line[2 * step];
    const int32_t value3 = line[3 * step];
    const int32_t value4 = UpperHalfZero ? 0 : line[4 * step];
    const int32_t value5 = UpperHalfZero ? 0 : line[5 * step];
    const int32_t value6 = UpperHalfZero ? 0 : line[6 * step];
    const int32_t value7 = UpperHalfZero ? 0 : line[7 * step];

    // pl_mpeg's names (b, tmp, m, x, y) for the butterfly's intermediate values.
    const int32_t b1 = value4;
    const int32_t b3 = value2 + value6;
    const int32_t b4 = value5 - value3;
    const int32_t tmp1 = value1 + value7;
    const int32_t tmp2 = value3 + value5;
    const int32_t b6 = value1 - value7;
    const int32_t b7 = tmp1 + tmp2;
    const int32_t m0 = value0;
    const int32_t x4 = ((b6 * 473 - b4 * 196 + 128) >> 8) - b7;
    const int32_t x0 = x4 - (((tmp1 - tmp2) * 362 + 128) >> 8);
    const int32_t x1 = m0 - b1;
    const int32_t x2 = (((value2 - value6) * 362 + 128) >> 8) - b3;
    const int32_t x3 = m0 + b1;
    const int32_t y3 = x1 + x2;
    const int32_t y4 = x3 + b3;
    const int32_t y5 = x1 - x2;
    const int32_t y6 = x3 - b3;
    const int32_t y7 = -x0 - ((b4 * 473 + b6 * 196 + 128) >> 8);
    const int32_t results[8] = {b7 + y4, x4 + y3, y5 - x0, y6 - y7, y6 + y7, x0 + y5, y3 - x4, y4 - b7};
    for (int index = 0; index < 8; index++) {
        if constexpr (Final)
            output[index * outputStep] = static_cast<Output>(std::clamp((results[index] + 128) >> 8, -32768, 32767));
        else
            output[index * outputStep] = static_cast<Output>(results[index]);
    }
}

int16_t RoundedConstant(int32_t value)
{
    return static_cast<int16_t>(std::clamp((value + 128) >> 8, -32768, 32767));
}

// The column pass over the columns in columns (the others are zero, and so are rows 4 to 7 with LowerRowsZero), into
// the first width columns of intermediate.
template <bool LowerRowsZero>
void TransformColumns(const int32_t *coefficients, uint32_t columns, int width, int32_t *intermediate)
{
    for (int column = 0; column < width; column++) {
        if ((columns & (1u << column)) != 0) {
            TransformLine<LowerRowsZero, false>(coefficients + column, 8, intermediate + column, 8);
            continue;
        }
        for (int row = 0; row < 8; row++)
            intermediate[row * 8 + column] = 0;
    }
}

}  // namespace

void InverseTransform(const int32_t *coefficients, uint32_t columns, uint32_t rows, int16_t *output)
{
    // Only the first row: every row of the column pass's result is that row, so one row pass makes all eight.
    if (rows <= 1) {
        if ((columns & 0xF0) == 0)
            TransformLine<true, true>(coefficients, 1, output, 1);
        else
            TransformLine<false, true>(coefficients, 1, output, 1);
        for (int row = 1; row < 8; row++)
            std::copy_n(output, 8, output + row * 8);
        return;
    }

    int32_t intermediate[64];
    const bool lowerRowsZero = (rows & 0xF0) == 0;
    // Only the first column: each row of the column pass's result has only its first value.
    if (columns == 1) {
        if (lowerRowsZero)
            TransformLine<true, false>(coefficients, 8, intermediate, 8);
        else
            TransformLine<false, false>(coefficients, 8, intermediate, 8);
        for (int row = 0; row < 8; row++)
            std::fill_n(output + row * 8, 8, RoundedConstant(intermediate[row * 8]));
        return;
    }

    const bool rightColumnsZero = (columns & 0xF0) == 0;
    const int width = rightColumnsZero ? 4 : 8;
    if (lowerRowsZero)
        TransformColumns<true>(coefficients, columns, width, intermediate);
    else
        TransformColumns<false>(coefficients, columns, width, intermediate);
    for (int row = 0; row < 8; row++) {
        if (rightColumnsZero)
            TransformLine<true, true>(intermediate + row * 8, 1, output + row * 8, 1);
        else
            TransformLine<false, true>(intermediate + row * 8, 1, output + row * 8, 1);
    }
}

}  // namespace xodk::media::video
