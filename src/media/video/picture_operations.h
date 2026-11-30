// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The MPEG video decoder's work on pixels, in two implementations that give the same bytes: portable C++
// (picture_operations.cpp) and MMX with the Pentium III's SSE integer instructions (pavgb, movntq, prefetch,
// sfence; picture_operations_simd.cpp). tests/video_decoder_host checks one against the other.
//
//   - motion compensation: a block predicted from a reference picture at a half-pixel position, as pl_mpeg rounds it:
//     the average of two pixels (a + b + 1) >> 1, of four (a + b + c + d + 2) >> 2, and a bidirectional prediction's
//     second half averaged with its first, (first + second + 1) >> 1;
//   - a block's inverse transform written to the picture, or added to the prediction there, clamped to 0 to 255;
//   - MPEG-2's inverse transform (accurate_inverse_transform.h);
//   - rows of a finished picture copied to memory the GPU reads (write-combined), without reading that memory and
//     without keeping the rows in the processor's caches.
//
// The SIMD functions leave the MMX registers in use: the decoder calls finishSIMD before it uses floating point again.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace xodk::media::video {

struct PictureOperations {
    // Predicts a block 16 pixels wide for luma (8 for chroma) and rows rows high into destination from reference, both
    // pitch bytes a row (a frame's rows, or one field's with twice the frame's pitch). Indexed by
    // (average << 2) | (halfRight << 1) | halfDown: halfRight and halfDown take the half-pixel position to the right or
    // below; average puts the prediction's rounded average with destination's pixels there instead of the prediction
    // (a bidirectional or dual-prime prediction's second half).
    using Predict = void (*)(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows);
    std::array<Predict, 8> predictLuma;
    std::array<Predict, 8> predictChroma;

    // Writes an 8 x 8 block of the inverse transform's output (row by row) to destination, or adds it to the pixels
    // there, clamped to 0 to 255.
    void (*putBlock)(const int16_t *block, uint8_t *destination, ptrdiff_t pitch);
    void (*addBlock)(const int16_t *block, uint8_t *destination, ptrdiff_t pitch);
    // The same for a block whose 64 values are all value (one with only a DC coefficient).
    void (*putConstant)(int value, uint8_t *destination, ptrdiff_t pitch);
    void (*addConstant)(int value, uint8_t *destination, ptrdiff_t pitch);

    // MPEG-2's fixed-point inverse transform (accurate_inverse_transform.h) of coefficients into output, or written to
    // destination or added to the pixels there as putBlock and addBlock do: rows has bit n set for each row n to
    // transform (the others are zero; row 7 is not read when correction is not zero), columns has bit n clear when
    // column n is zero (more bits may be set), and correction (-1, 0 or 1) times coefficient 63's pattern is added.
    void (*accurateTransform)(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, int16_t *output);
    void (*putAccurateTransform)(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch);
    void (*addAccurateTransform)(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch);

    // Copies rows of width bytes (a multiple of 8) from source to destination (write-combined memory the processor
    // does not read). finishStreaming makes the copies visible to the GPU before anything written after it.
    void (*streamRows)(uint8_t *destination, ptrdiff_t destinationPitch, const uint8_t *source, ptrdiff_t sourcePitch, uint32_t width, uint32_t rows);
    void (*finishStreaming)();

    // Asks for rows of a reference picture (from bytes on, pitch apart, a 32-byte line or two each) to be read into
    // the caches ahead of their use; may do nothing.
    void (*prefetchRows)(const uint8_t *bytes, ptrdiff_t pitch, uint32_t rows);

    // Ends the SIMD functions' use of the MMX registers (EMMS), so floating point works again.
    void (*finishSIMD)();

    const char *name;
};

extern const PictureOperations PORTABLE_PICTURE_OPERATIONS;
// Null where the SIMD implementation is not built (a processor other than x86).
extern const PictureOperations *const SIMD_PICTURE_OPERATIONS;

// The implementation the decoders use: the SIMD one where it is built, unless a test chose otherwise.
[[nodiscard]] const PictureOperations &GetPictureOperations();
void SetPictureOperations(const PictureOperations &operations);

// How many macroblocks ahead the decoder asks for reference rows (prefetchRows, at the vector of the macroblock it
// predicts now); 0 for none, the default: on the 1.6 none was fastest (720p 18.72 ms a picture, one ahead 18.93, two
// ahead 18.92; 2026-11-27). The benchmark keeps comparing them.
inline constexpr uint32_t DEFAULT_PREFETCH_DISTANCE = 0;
[[nodiscard]] uint32_t GetPrefetchDistance();
void SetPrefetchDistance(uint32_t macroblocks);

// --- The inverse transform (inverse_transform.cpp, shared by both implementations)

// pl_mpeg's inverse DCT of coefficients (row order, dequantised and multiplied by PREMULTIPLIER) into output, each value
// clamped to -32768 to 32767 (which keeps the 0 to 255 clamp after it exact). columns and rows have bit n set when
// column (or row) n has a coefficient that is not zero; the others are skipped, which gives the same values.
void InverseTransform(const int32_t *coefficients, uint32_t columns, uint32_t rows, int16_t *output);

}  // namespace xodk::media::video
