// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The portable implementation of the decoder's work on pixels (picture_operations.h), the reference the SIMD one is
// checked against, and the choice between them. The predictions round as pl_mpeg's do (third_party/pl_mpeg,
// plm_video_process_macroblock).

#include "media/video/picture_operations.h"

#include "media/video/accurate_inverse_transform.h"

#include <algorithm>
#include <cstring>

namespace xodk::media::video {

// --- Motion compensation

namespace {

template <int Width, bool Average, bool HalfRight, bool HalfDown>
void Predict(uint8_t *destination, const uint8_t *reference, ptrdiff_t pitch, int rows)
{
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < Width; column++) {
            const uint8_t *pixel = reference + column;
            int value = pixel[0];
            if constexpr (HalfRight && HalfDown)
                value = (pixel[0] + pixel[1] + pixel[pitch] + pixel[pitch + 1] + 2) >> 2;
            else if constexpr (HalfRight)
                value = (pixel[0] + pixel[1] + 1) >> 1;
            else if constexpr (HalfDown)
                value = (pixel[0] + pixel[pitch] + 1) >> 1;
            if constexpr (Average)
                value = (destination[column] + value + 1) >> 1;
            destination[column] = static_cast<uint8_t>(value);
        }
        destination += pitch;
        reference += pitch;
    }
}

template <int Width>
constexpr std::array<PictureOperations::Predict, 8> PREDICTIONS = {
    Predict<Width, false, false, false>, Predict<Width, false, false, true>, Predict<Width, false, true, false>, Predict<Width, false, true, true>,
    Predict<Width, true, false, false>,  Predict<Width, true, false, true>,  Predict<Width, true, true, false>,  Predict<Width, true, true, true>,
};

}  // namespace

// --- Blocks

namespace {

uint8_t Clamp(int value)
{
    return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

void PutBlock(const int16_t *block, uint8_t *destination, ptrdiff_t pitch)
{
    for (int row = 0; row < 8; row++) {
        for (int column = 0; column < 8; column++)
            destination[column] = Clamp(block[row * 8 + column]);
        destination += pitch;
    }
}

void AddBlock(const int16_t *block, uint8_t *destination, ptrdiff_t pitch)
{
    for (int row = 0; row < 8; row++) {
        for (int column = 0; column < 8; column++)
            destination[column] = Clamp(destination[column] + block[row * 8 + column]);
        destination += pitch;
    }
}

void PutConstant(int value, uint8_t *destination, ptrdiff_t pitch)
{
    const uint8_t clamped = Clamp(value);
    for (int row = 0; row < 8; row++) {
        std::memset(destination, clamped, 8);
        destination += pitch;
    }
}

void AddConstant(int value, uint8_t *destination, ptrdiff_t pitch)
{
    for (int row = 0; row < 8; row++) {
        for (int column = 0; column < 8; column++)
            destination[column] = Clamp(destination[column] + value);
        destination += pitch;
    }
}

}  // namespace

// --- Copies, prefetching

namespace {

// MPEG-2's transform into a block, then written or added.
void PutAccurateTransform(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    int16_t block[64];
    FixedPointInverseTransform(coefficients, columns, rows, correction, block);
    PutBlock(block, destination, pitch);
}

void AddAccurateTransform(const int16_t *coefficients, uint32_t columns, uint32_t rows, int correction, uint8_t *destination, ptrdiff_t pitch)
{
    int16_t block[64];
    FixedPointInverseTransform(coefficients, columns, rows, correction, block);
    AddBlock(block, destination, pitch);
}

void StreamRows(uint8_t *destination, ptrdiff_t destinationPitch, const uint8_t *source, ptrdiff_t sourcePitch, uint32_t width, uint32_t rows)
{
    for (uint32_t row = 0; row < rows; row++) {
        std::memcpy(destination, source, width);
        destination += destinationPitch;
        source += sourcePitch;
    }
}

void FinishStreaming()
{
    // Plain stores need nothing more.
}

void PrefetchRows(const uint8_t *, ptrdiff_t, uint32_t)
{
    // The portable implementation does not prefetch.
}

void FinishSIMD()
{
    // No SIMD registers were used.
}

}  // namespace

const PictureOperations PORTABLE_PICTURE_OPERATIONS = {
    .predictLuma = PREDICTIONS<16>,
    .predictChroma = PREDICTIONS<8>,
    .putBlock = PutBlock,
    .addBlock = AddBlock,
    .putConstant = PutConstant,
    .addConstant = AddConstant,
    .accurateTransform = FixedPointInverseTransform,
    .putAccurateTransform = PutAccurateTransform,
    .addAccurateTransform = AddAccurateTransform,
    .streamRows = StreamRows,
    .finishStreaming = FinishStreaming,
    .prefetchRows = PrefetchRows,
    .finishSIMD = FinishSIMD,
    .name = "portable",
};

// --- Choosing

// The implementation the decoders use (null until the first GetPictureOperations), and how far ahead they prefetch.
namespace {

const PictureOperations *selectedOperations = nullptr;
uint32_t prefetchDistance = DEFAULT_PREFETCH_DISTANCE;

}  // namespace

const PictureOperations &GetPictureOperations()
{
    if (selectedOperations == nullptr)
        selectedOperations = SIMD_PICTURE_OPERATIONS != nullptr ? SIMD_PICTURE_OPERATIONS : &PORTABLE_PICTURE_OPERATIONS;
    return *selectedOperations;
}

void SetPictureOperations(const PictureOperations &operations)
{
    selectedOperations = &operations;
}

uint32_t GetPrefetchDistance()
{
    return prefetchDistance;
}

void SetPrefetchDistance(uint32_t macroblocks)
{
    prefetchDistance = macroblocks;
}

}  // namespace xodk::media::video
