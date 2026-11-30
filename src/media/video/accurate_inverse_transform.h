// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// MPEG-2's inverse DCT, accurate to IEEE Std 1180-1990 as ISO/IEC 13818-2 Annex A requires: its fixed-point arithmetic
// and constants, shared by the portable implementation (accurate_inverse_transform.cpp) and the MMX one
// (picture_operations_simd.cpp), which give the same bits. tests/video_decoder_host measures it against IEEE 1180 and
// compares the two.
//
// The transform is the definition's two matrix products, each in 32-bit sums of 16-bit products (what MMX's pmaddwd
// makes, four products into two sums at a time), with one rounding between them:
//
//   - the row pass: each row v's eight values R[v][x] = (sum over u of F[v][u] * ROW_CONSTANTS[u][x] + 2^11) >> 12,
//     saturated to 16 bits: the one-dimensional inverse DCT in INTERMEDIATE_BITS (4) fractional bits, its constants
//     the basis functions in 16;
//   - the column pass: each place's f[y][x] = (sum over v of R[v][x] * COLUMN_CONSTANTS[v][y] + CORRECTIONS[c][y][x])
//     >> 19, saturated to 16 bits, its constants in 15 fractional bits. CORRECTIONS holds the rounding, 2^18, plus c
//     (-1, 0 or 1) times the pattern of coefficient 63 in 19 fractional bits (below).
//
// The sums are exact (no 32-bit sum can overflow, below), so the order they are added in does not change them: the
// passes may skip rows and columns of zeros, and pair the terms as MMX does, and still give the same values.
//
// Mismatch control (13818-2 §7.4.4) toggles coefficient 63 in about half the blocks, which alone would make every
// row and column of a sparse block worth transforming. A block whose row 7 is zero but for coefficient 63 being 1 or
// -1 therefore leaves that coefficient out of the row pass and has its exact pattern added in the column pass
// (correction c = the coefficient), which also keeps the row pass's rounding out of it.
//
// Ranges: the row pass's sums stay below 2^31 for any coefficients from -2048 to 2047 (8 * 2048 * 32138). Its values
// fit 16 bits, and the column pass's sums stay below 2^31, while every row's coefficient magnitudes add up to at most
// WIDE_ROW_SUM: R is then at most 24105 in magnitude, the column pass's sum at most 2.65 * 2^15 * 24105 + 2^19
// (2.09 * 10^9; accurate_inverse_transform.cpp checks both at compile time). Blocks beyond it, which a picture of real
// pixels does not make (none of IEEE 1180's) but a stream may carry, take a 64-bit transform instead (the factorisation
// in accurate_inverse_transform.cpp), which both implementations share.

#pragma once

#include "media/video/picture_operations.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace xodk::media::video {

// --- The constants

inline constexpr int ROW_CONSTANT_BITS = 16;
inline constexpr int COLUMN_CONSTANT_BITS = 15;
inline constexpr int INTERMEDIATE_BITS = 4;
inline constexpr int ROW_SHIFT = ROW_CONSTANT_BITS - INTERMEDIATE_BITS;
inline constexpr int COLUMN_SHIFT = COLUMN_CONSTANT_BITS + INTERMEDIATE_BITS;
inline constexpr int32_t ROW_ROUNDING = 1 << (ROW_SHIFT - 1);

// The largest sum of a row's coefficient magnitudes the fixed-point transform takes (the file comment).
inline constexpr int WIDE_ROW_SUM = 3072;

namespace accurate_transform {

// cos(m * pi / 16) for m from 0 to 8.
inline constexpr double COSINES[9] = {
    1.0,
    0.98078528040323044913,
    0.92387953251128675613,
    0.83146961230254523708,
    0.70710678118654752440,
    0.55557023301960222474,
    0.38268343236508977173,
    0.19509032201612826785,
    0.0,
};

constexpr double CosineOfSixteenths(int multiple)
{
    multiple %= 32;
    if (multiple > 16)
        multiple = 32 - multiple;
    if (multiple > 8)
        return -COSINES[16 - multiple];
    return COSINES[multiple];
}

// The inverse DCT's basis function u at place k: C(u) / 2 * cos((2k + 1) u pi / 16), C(0) = 1 / sqrt(2), else 1.
constexpr double Basis(int place, int frequency)
{
    return (frequency == 0 ? 0.35355339059327376220 : 0.5) * CosineOfSixteenths((2 * place + 1) * frequency);
}

// To the nearest integer, halves away from zero.
constexpr int32_t Round(double value)
{
    return value >= 0 ? static_cast<int32_t>(value + 0.5) : -static_cast<int32_t>(-value + 0.5);
}

constexpr std::array<std::array<int16_t, 8>, 8> MakeConstants(int bits)
{
    std::array<std::array<int16_t, 8>, 8> constants{};
    for (int frequency = 0; frequency < 8; frequency++) {
        for (int place = 0; place < 8; place++)
            constants[frequency][place] = static_cast<int16_t>(Round(Basis(place, frequency) * (1 << bits)));
    }
    return constants;
}

constexpr std::array<std::array<int32_t, 64>, 3> MakeCorrections()
{
    std::array<std::array<int32_t, 64>, 3> corrections{};
    for (int sign = -1; sign <= 1; sign++) {
        for (int row = 0; row < 8; row++) {
            for (int column = 0; column < 8; column++) {
                const int32_t pattern = Round(Basis(row, 7) * Basis(column, 7) * (1 << COLUMN_SHIFT));
                corrections[sign + 1][row * 8 + column] = (1 << (COLUMN_SHIFT - 1)) + sign * pattern;
            }
        }
    }
    return corrections;
}

}  // namespace accurate_transform

// ROW_CONSTANTS[u][x] and COLUMN_CONSTANTS[v][y]: the basis functions in 16 and 15 fractional bits.
inline constexpr std::array<std::array<int16_t, 8>, 8> ROW_CONSTANTS = accurate_transform::MakeConstants(ROW_CONSTANT_BITS);
inline constexpr std::array<std::array<int16_t, 8>, 8> COLUMN_CONSTANTS = accurate_transform::MakeConstants(COLUMN_CONSTANT_BITS);

// CORRECTIONS[c + 1][y * 8 + x]: the column pass's rounding plus c times coefficient 63's pattern.
inline constexpr std::array<std::array<int32_t, 64>, 3> CORRECTIONS = accurate_transform::MakeCorrections();

// --- The transform

// The fixed-point transform as accurateTransform in picture_operations.h describes it, in portable C++.
void FixedPointInverseTransform(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, int16_t *output);

// The inverse DCT of coefficients (row order, dequantised, -2048 to 2047) into output, each value saturated to -32768 to
// 32767, with operations' accurateTransform, or the 64-bit transform when wide. columns and rows have bit n set when
// column (or row) n of coefficients 0 to 62 has one that is not zero (more bits may be set); coefficient 63 is read
// whatever they say. wide: a row's coefficient magnitudes add up to more than WIDE_ROW_SUM.
void AccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide, int16_t *output);

// The same written to destination, or added to the pixels there, clamped to 0 to 255 (putBlock, addBlock).
void PutAccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide,
                                 uint8_t *destination, ptrdiff_t pitch);
void AddAccurateInverseTransform(const PictureOperations &operations, const int16_t *coefficients, uint32_t columns, uint32_t rows, bool wide,
                                 uint8_t *destination, ptrdiff_t pitch);

// Whether a row of coefficients has magnitudes adding up to more than WIDE_ROW_SUM (AccurateInverseTransform's wide).
[[nodiscard]] bool IsWide(const int16_t *coefficients);

}  // namespace xodk::media::video
