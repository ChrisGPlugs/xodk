// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2007-2010 The Nouveau Project
// SPDX-FileCopyrightText: 2012 Red Hat, Inc.
// SPDX-FileCopyrightText: 2026 nxdk-gles11 contributors
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV2A texture swizzling (<xodk/graphics/swizzle.hpp>). The Z-order bit interleaving and the mask-increment walk come
// from the MIT-licensed Nouveau/Mesa nv30 texture code (https://en.wikipedia.org/wiki/Z-order_curve).
//
// A coordinate's swizzled offset is advanced with a mask increment: offset = (offset - mask) & mask adds one to the
// coordinate's bits inside the mask. The fast path walks the image in 2x2 blocks: four consecutive swizzled pixels are
// always one 2x2 block of the image (x0 picks the column, y0 the row), so it needs one increment per four pixels and
// copies each row of a block as one fixed-size run. At block granularity the lowest mask bit of each axis is fixed by
// the position inside the block, so block offsets advance with the masks less their lowest bit.

#include <cassert>
#include <cstddef>
#include <cstring>
#include <xodk/graphics/swizzle.hpp>
#include <xmmintrin.h>

namespace xodk::graphics::gpu {

namespace {

// Which bits of a swizzled offset belong to each axis. For a 2D 8x32 texture (3 bits of x, 5 of y): x 00010101,
// y 11101010, z 0, giving the offset layout yyyxyxyx.
struct SwizzleMasks {
    uint32_t x;
    uint32_t y;
    uint32_t z;
};

SwizzleMasks MasksFor(unsigned int width, unsigned int height, unsigned int depth)
{
    SwizzleMasks masks{0, 0, 0};
    uint32_t bit = 1;
    uint32_t maskBit = 1;
    bool done = false;
    while (!done) {
        done = true;
        if (bit < width) {
            masks.x |= maskBit;
            maskBit <<= 1;
            done = false;
        }
        if (bit < height) {
            masks.y |= maskBit;
            maskBit <<= 1;
            done = false;
        }
        if (bit < depth) {
            masks.z |= maskBit;
            maskBit <<= 1;
            done = false;
        }
        bit <<= 1;
    }
    // The masks share no bit and cover the offset.
    assert((masks.x ^ masks.y ^ masks.z) == maskBit - 1);
    return masks;
}

// The next offset of a coordinate whose bits are mask.
uint32_t NextOffset(uint32_t offset, uint32_t mask)
{
    return (offset - mask) & mask;
}

// The offset of coordinate value along an axis whose bits are mask: the value's bits spread over the mask's, lowest
// first.
uint32_t OffsetOf(uint32_t value, uint32_t mask)
{
    uint32_t offset = 0;
    for (uint32_t bit = 1; mask != 0 && value >= bit; bit <<= 1) {
        uint32_t lowest = mask & (~mask + 1u);
        if ((value & bit) != 0)
            offset |= lowest;
        mask &= mask - 1u;
    }
    return offset;
}

// Copies the pixels of a box between a linear layout and a swizzled texture, one pixel at a time; toSwizzled picks the
// direction.
void CopySubBox(uint8_t *linear, unsigned int rowPitch, unsigned int slicePitch, const SwizzledBox &box, uint8_t *swizzled, unsigned int textureWidth,
                unsigned int textureHeight, unsigned int textureDepth, unsigned int bytesPerPixel, bool toSwizzled)
{
    SwizzleMasks masks = MasksFor(textureWidth, textureHeight, textureDepth);
    uint32_t startX = OffsetOf(box.x, masks.x);
    uint32_t offsetZ = OffsetOf(box.z, masks.z);
    for (unsigned int z = 0; z < box.depth; z++) {
        uint8_t *slice = linear + static_cast<size_t>(z) * slicePitch;
        uint32_t offsetY = OffsetOf(box.y, masks.y);
        for (unsigned int y = 0; y < box.height; y++) {
            uint8_t *pixel = slice + static_cast<size_t>(y) * rowPitch;
            uint32_t offsetX = startX;
            for (unsigned int x = 0; x < box.width; x++) {
                uint8_t *texel = swizzled + (static_cast<size_t>(offsetZ) + offsetY + offsetX) * bytesPerPixel;
                if (toSwizzled)
                    std::memcpy(texel, pixel, bytesPerPixel);
                else
                    std::memcpy(pixel, texel, bytesPerPixel);
                pixel += bytesPerPixel;
                offsetX = NextOffset(offsetX, masks.x);
            }
            offsetY = NextOffset(offsetY, masks.y);
        }
        offsetZ = NextOffset(offsetZ, masks.z);
    }
}

// The fast 2D path, one instance per common pixel size.
template <unsigned int BYTES_PER_PIXEL>
void SwizzleBlocks(const uint8_t *linear, unsigned int width, unsigned int height, uint8_t *swizzled, unsigned int pitch)
{
    SwizzleMasks masks = MasksFor(width, height, 1);
    const uint32_t stepX = masks.x & (masks.x - 1u);
    const uint32_t stepY = masks.y & (masks.y - 1u);
    uint32_t offsetY = 0;
    for (unsigned int y = 0; y < height; y += 2) {
        const uint8_t *row0 = linear + static_cast<size_t>(y) * pitch;
        const uint8_t *row1 = row0 + pitch;
        uint32_t offsetX = 0;
        for (unsigned int x = 0; x < width; x += 2) {
            uint8_t *block = swizzled + static_cast<size_t>(offsetY + offsetX) * BYTES_PER_PIXEL;
            std::memcpy(block, row0, 2 * BYTES_PER_PIXEL);
            std::memcpy(block + 2 * BYTES_PER_PIXEL, row1, 2 * BYTES_PER_PIXEL);
            row0 += 2 * BYTES_PER_PIXEL;
            row1 += 2 * BYTES_PER_PIXEL;
            offsetX = NextOffset(offsetX, stepX);
        }
        offsetY = NextOffset(offsetY, stepY);
    }
}

template <unsigned int BYTES_PER_PIXEL>
void UnswizzleBlocks(const uint8_t *swizzled, unsigned int width, unsigned int height, uint8_t *linear, unsigned int pitch)
{
    SwizzleMasks masks = MasksFor(width, height, 1);
    const uint32_t stepX = masks.x & (masks.x - 1u);
    const uint32_t stepY = masks.y & (masks.y - 1u);
    uint32_t offsetY = 0;
    for (unsigned int y = 0; y < height; y += 2) {
        uint8_t *row0 = linear + static_cast<size_t>(y) * pitch;
        uint32_t offsetX = 0;
        for (unsigned int x = 0; x < width; x += 2) {
            const uint8_t *block = swizzled + static_cast<size_t>(offsetY + offsetX) * BYTES_PER_PIXEL;
            std::memcpy(row0, block, 2 * BYTES_PER_PIXEL);
            std::memcpy(row0 + pitch, block + 2 * BYTES_PER_PIXEL, 2 * BYTES_PER_PIXEL);
            row0 += 2 * BYTES_PER_PIXEL;
            offsetX = NextOffset(offsetX, stepX);
        }
        offsetY = NextOffset(offsetY, stepY);
    }
}

// 32 bits per pixel, the commonest format: a block's two 8-byte rows go into the halves of one SSE register and out as
// one 16-byte store (and back), half the memory operations of two 8-byte copies.
template <>
void SwizzleBlocks<4>(const uint8_t *linear, unsigned int width, unsigned int height, uint8_t *swizzled, unsigned int pitch)
{
    SwizzleMasks masks = MasksFor(width, height, 1);
    const uint32_t stepX = masks.x & (masks.x - 1u);
    const uint32_t stepY = masks.y & (masks.y - 1u);
    uint32_t offsetY = 0;
    for (unsigned int y = 0; y < height; y += 2) {
        const uint8_t *row0 = linear + static_cast<size_t>(y) * pitch;
        const uint8_t *row1 = row0 + pitch;
        uint32_t offsetX = 0;
        for (unsigned int x = 0; x < width; x += 2) {
            uint8_t *block = swizzled + static_cast<size_t>(offsetY + offsetX) * 4;
            __m128 pixels = _mm_loadl_pi(_mm_setzero_ps(), reinterpret_cast<const __m64 *>(row0));
            pixels = _mm_loadh_pi(pixels, reinterpret_cast<const __m64 *>(row1));
            _mm_storeu_ps(reinterpret_cast<float *>(block), pixels);
            row0 += 8;
            row1 += 8;
            offsetX = NextOffset(offsetX, stepX);
        }
        offsetY = NextOffset(offsetY, stepY);
    }
}

template <>
void UnswizzleBlocks<4>(const uint8_t *swizzled, unsigned int width, unsigned int height, uint8_t *linear, unsigned int pitch)
{
    SwizzleMasks masks = MasksFor(width, height, 1);
    const uint32_t stepX = masks.x & (masks.x - 1u);
    const uint32_t stepY = masks.y & (masks.y - 1u);
    uint32_t offsetY = 0;
    for (unsigned int y = 0; y < height; y += 2) {
        uint8_t *row0 = linear + static_cast<size_t>(y) * pitch;
        uint32_t offsetX = 0;
        for (unsigned int x = 0; x < width; x += 2) {
            const uint8_t *block = swizzled + static_cast<size_t>(offsetY + offsetX) * 4;
            const __m128 pixels = _mm_loadu_ps(reinterpret_cast<const float *>(block));
            _mm_storel_pi(reinterpret_cast<__m64 *>(row0), pixels);
            _mm_storeh_pi(reinterpret_cast<__m64 *>(row0 + pitch), pixels);
            row0 += 8;
            offsetX = NextOffset(offsetX, stepX);
        }
        offsetY = NextOffset(offsetY, stepY);
    }
}

// Whether the fast path takes the box: one slice of even width and height, at least 2x2. It returns false for pixel
// sizes it has no instance of.
bool SwizzleFast(const uint8_t *linear, unsigned int width, unsigned int height, unsigned int depth, uint8_t *swizzled, unsigned int pitch,
                 unsigned int bytesPerPixel)
{
    if (depth != 1 || width < 2 || height < 2 || ((width | height) & 1u) != 0)
        return false;
    switch (bytesPerPixel) {
    case 1:
        SwizzleBlocks<1>(linear, width, height, swizzled, pitch);
        return true;
    case 2:
        SwizzleBlocks<2>(linear, width, height, swizzled, pitch);
        return true;
    case 3:
        SwizzleBlocks<3>(linear, width, height, swizzled, pitch);
        return true;
    case 4:
        SwizzleBlocks<4>(linear, width, height, swizzled, pitch);
        return true;
    default:
        return false;
    }
}

bool UnswizzleFast(const uint8_t *swizzled, unsigned int width, unsigned int height, unsigned int depth, uint8_t *linear, unsigned int pitch,
                   unsigned int bytesPerPixel)
{
    if (depth != 1 || width < 2 || height < 2 || ((width | height) & 1u) != 0)
        return false;
    switch (bytesPerPixel) {
    case 1:
        UnswizzleBlocks<1>(swizzled, width, height, linear, pitch);
        return true;
    case 2:
        UnswizzleBlocks<2>(swizzled, width, height, linear, pitch);
        return true;
    case 3:
        UnswizzleBlocks<3>(swizzled, width, height, linear, pitch);
        return true;
    case 4:
        UnswizzleBlocks<4>(swizzled, width, height, linear, pitch);
        return true;
    default:
        return false;
    }
}

}  // namespace

// The general path, one pixel at a time: 3D boxes, odd sizes and other pixel sizes.
void SwizzleBox(const uint8_t *linear, unsigned int width, unsigned int height, unsigned int depth, uint8_t *swizzled, unsigned int rowPitch,
                unsigned int slicePitch, unsigned int bytesPerPixel)
{
    if (SwizzleFast(linear, width, height, depth, swizzled, rowPitch, bytesPerPixel))
        return;
    SwizzleMasks masks = MasksFor(width, height, depth);
    uint32_t offsetZ = 0;
    for (unsigned int z = 0; z < depth; z++) {
        const uint8_t *slice = linear + static_cast<size_t>(z) * slicePitch;
        uint32_t offsetY = 0;
        for (unsigned int y = 0; y < height; y++) {
            const uint8_t *pixel = slice + static_cast<size_t>(y) * rowPitch;
            uint32_t offsetX = 0;
            for (unsigned int x = 0; x < width; x++) {
                std::memcpy(swizzled + (static_cast<size_t>(offsetZ) + offsetY + offsetX) * bytesPerPixel, pixel, bytesPerPixel);
                pixel += bytesPerPixel;
                offsetX = NextOffset(offsetX, masks.x);
            }
            offsetY = NextOffset(offsetY, masks.y);
        }
        offsetZ = NextOffset(offsetZ, masks.z);
    }
}

void UnswizzleBox(const uint8_t *swizzled, unsigned int width, unsigned int height, unsigned int depth, uint8_t *linear, unsigned int rowPitch,
                  unsigned int slicePitch, unsigned int bytesPerPixel)
{
    if (UnswizzleFast(swizzled, width, height, depth, linear, rowPitch, bytesPerPixel))
        return;
    SwizzleMasks masks = MasksFor(width, height, depth);
    uint32_t offsetZ = 0;
    for (unsigned int z = 0; z < depth; z++) {
        uint8_t *slice = linear + static_cast<size_t>(z) * slicePitch;
        uint32_t offsetY = 0;
        for (unsigned int y = 0; y < height; y++) {
            uint8_t *pixel = slice + static_cast<size_t>(y) * rowPitch;
            uint32_t offsetX = 0;
            for (unsigned int x = 0; x < width; x++) {
                std::memcpy(pixel, swizzled + (static_cast<size_t>(offsetZ) + offsetY + offsetX) * bytesPerPixel, bytesPerPixel);
                pixel += bytesPerPixel;
                offsetX = NextOffset(offsetX, masks.x);
            }
            offsetY = NextOffset(offsetY, masks.y);
        }
        offsetZ = NextOffset(offsetZ, masks.z);
    }
}

// A whole texture goes through the fast paths above; a part of one pixel by pixel.
void SwizzleSubBox(const uint8_t *linear, unsigned int rowPitch, unsigned int slicePitch, const SwizzledBox &box, uint8_t *swizzled,
                   unsigned int textureWidth, unsigned int textureHeight, unsigned int textureDepth, unsigned int bytesPerPixel)
{
    if (box.x == 0 && box.y == 0 && box.z == 0 && box.width == textureWidth && box.height == textureHeight && box.depth == textureDepth) {
        SwizzleBox(linear, textureWidth, textureHeight, textureDepth, swizzled, rowPitch, slicePitch, bytesPerPixel);
        return;
    }
    CopySubBox(const_cast<uint8_t *>(linear), rowPitch, slicePitch, box, swizzled, textureWidth, textureHeight, textureDepth, bytesPerPixel, true);
}

void UnswizzleSubBox(const uint8_t *swizzled, unsigned int textureWidth, unsigned int textureHeight, unsigned int textureDepth,
                     const SwizzledBox &box, uint8_t *linear, unsigned int rowPitch, unsigned int slicePitch, unsigned int bytesPerPixel)
{
    if (box.x == 0 && box.y == 0 && box.z == 0 && box.width == textureWidth && box.height == textureHeight && box.depth == textureDepth) {
        UnswizzleBox(swizzled, textureWidth, textureHeight, textureDepth, linear, rowPitch, slicePitch, bytesPerPixel);
        return;
    }
    CopySubBox(linear, rowPitch, slicePitch, box, const_cast<uint8_t *>(swizzled), textureWidth, textureHeight, textureDepth, bytesPerPixel, false);
}

}  // namespace xodk::graphics::gpu
