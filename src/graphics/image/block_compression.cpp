// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// DXT blocks from texels (image_private.h): DXT1, DXT3 and DXT5 as S3TC (the EXT_texture_compression_s3tc
// specification) lays them out, for Compress, OpenGL's compression on upload (src/engines/opengl/texture/compression.cpp)
// and tools/texture_compressor. stb_dxt (third_party/stb, public domain or MIT) chooses the colour endpoints and the alpha
// block of DXT5; DXT3's explicit alpha and DXT1's one-bit alpha are written here. Its functions are static here, so they
// cannot clash with a title's own copy.

#include "graphics/image/image_private.h"

#include <algorithm>
#include <array>
#include <cstring>

#define STB_DXT_STATIC
#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>

namespace xodk::graphics::image {

namespace {

constexpr int BLOCK_TEXELS = 16;
// Texels below this alpha are transparent in a DXT1 block with one-bit alpha.
constexpr uint8_t TRANSPARENT_BELOW = 128;
// DXT1's colour index of a transparent texel, in the three-colour mode (the first endpoint at most the second).
constexpr uint32_t TRANSPARENT_INDEX = 3;

uint16_t ReadColor(const uint8_t *bytes)
{
    return static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
}

void WriteColor(uint8_t *bytes, uint16_t color)
{
    bytes[0] = static_cast<uint8_t>(color);
    bytes[1] = static_cast<uint8_t>(color >> 8);
}

// A 5:6:5 colour as 8-bit red, green and blue.
std::array<int, 3> ExpandColor(uint16_t color)
{
    int red = (color >> 11) & 0x1F;
    int green = (color >> 5) & 0x3F;
    int blue = color & 0x1F;
    return {(red << 3) | (red >> 2), (green << 2) | (green >> 4), (blue << 3) | (blue >> 2)};
}

// The DXT1 colour block of 16 texels whose alpha says nothing: stb_dxt's, with every texel opaque (stb_dxt compares the
// whole texel, alpha included, to find blocks of one colour).
void CompressOpaqueColorBlock(const uint8_t *rgba, int mode, uint8_t *block)
{
    std::array<uint8_t, BLOCK_TEXELS * 4> opaque;
    std::memcpy(opaque.data(), rgba, opaque.size());
    for (int texel = 0; texel < BLOCK_TEXELS; texel++)
        opaque[texel * 4 + 3] = 255;
    stb_compress_dxt_block(block, opaque.data(), 0, mode);
}

// The DXT1 block of 16 texels with one-bit alpha: opaque blocks as CompressOpaqueColorBlock; a block with transparent
// texels in the three-colour mode (first endpoint at most the second), its opaque texels on the nearest of the two
// endpoints and their midpoint, the endpoints chosen for the opaque texels alone.
void CompressPunchThroughBlock(const uint8_t *rgba, int mode, uint8_t *block)
{
    int opaqueCount = 0;
    std::array<int, 3> sums = {0, 0, 0};
    for (int texel = 0; texel < BLOCK_TEXELS; texel++) {
        if (rgba[texel * 4 + 3] < TRANSPARENT_BELOW)
            continue;
        opaqueCount++;
        for (int channel = 0; channel < 3; channel++)
            sums[channel] += rgba[texel * 4 + channel];
    }
    if (opaqueCount == BLOCK_TEXELS) {
        CompressOpaqueColorBlock(rgba, mode, block);
        return;
    }
    if (opaqueCount == 0) {
        // Both endpoints 0 (the three-colour mode), every index transparent.
        std::memset(block, 0, 4);
        std::memset(block + 4, 0xFF, 4);
        return;
    }
    // The transparent texels take the opaque ones' average, so they do not pull the endpoints.
    std::array<uint8_t, BLOCK_TEXELS * 4> filled;
    std::memcpy(filled.data(), rgba, filled.size());
    for (int texel = 0; texel < BLOCK_TEXELS; texel++) {
        if (filled[texel * 4 + 3] >= TRANSPARENT_BELOW)
            continue;
        for (int channel = 0; channel < 3; channel++)
            filled[texel * 4 + channel] = static_cast<uint8_t>(sums[channel] / opaqueCount);
    }
    uint8_t opaqueBlock[8];
    CompressOpaqueColorBlock(filled.data(), mode, opaqueBlock);
    uint16_t first = std::min(ReadColor(opaqueBlock), ReadColor(opaqueBlock + 2));
    uint16_t second = std::max(ReadColor(opaqueBlock), ReadColor(opaqueBlock + 2));
    std::array<int, 3> firstColor = ExpandColor(first);
    std::array<int, 3> secondColor = ExpandColor(second);
    std::array<std::array<int, 3>, 3> palette = {firstColor, secondColor,
                                                  std::array<int, 3>{(firstColor[0] + secondColor[0]) / 2, (firstColor[1] + secondColor[1]) / 2,
                                                                     (firstColor[2] + secondColor[2]) / 2}};
    uint32_t indices = 0;
    for (int texel = 0; texel < BLOCK_TEXELS; texel++) {
        const uint8_t *color = rgba + texel * 4;
        uint32_t index = TRANSPARENT_INDEX;
        if (color[3] >= TRANSPARENT_BELOW) {
            int nearest = 0x7FFFFFFF;
            for (uint32_t candidate = 0; candidate < palette.size(); candidate++) {
                int distance = 0;
                for (int channel = 0; channel < 3; channel++)
                    distance += (color[channel] - palette[candidate][channel]) * (color[channel] - palette[candidate][channel]);
                if (distance < nearest) {
                    nearest = distance;
                    index = candidate;
                }
            }
        }
        indices |= index << (texel * 2);
    }
    WriteColor(block, first);
    WriteColor(block + 2, second);
    for (int byte = 0; byte < 4; byte++)
        block[4 + byte] = static_cast<uint8_t>(indices >> (byte * 8));
}

// DXT3's alpha: 4 bits a texel, the first texel in the low bits.
void CompressExplicitAlphaBlock(const uint8_t *rgba, uint8_t *block)
{
    std::memset(block, 0, 8);
    for (int texel = 0; texel < BLOCK_TEXELS; texel++) {
        auto alpha = static_cast<uint32_t>((rgba[texel * 4 + 3] * 15 + 127) / 255);
        block[texel / 2] |= static_cast<uint8_t>(alpha << ((texel % 2) * 4));
    }
}

}  // namespace

void CompressBlock(const uint8_t *rgba, CompressedFormat format, CompressionQuality quality, uint8_t *block)
{
    int mode = quality == CompressionQuality::BEST ? STB_DXT_HIGHQUAL : STB_DXT_NORMAL;
    switch (format) {
    case CompressedFormat::DXT1:
        CompressOpaqueColorBlock(rgba, mode, block);
        return;
    case CompressedFormat::DXT1_WITH_ALPHA:
        CompressPunchThroughBlock(rgba, mode, block);
        return;
    case CompressedFormat::DXT3:
        CompressExplicitAlphaBlock(rgba, block);
        CompressOpaqueColorBlock(rgba, mode, block + 8);
        return;
    case CompressedFormat::DXT5:
        stb_compress_dxt_block(block, rgba, 1, mode);
        return;
    }
}

}  // namespace xodk::graphics::image
