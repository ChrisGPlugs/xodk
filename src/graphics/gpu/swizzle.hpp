// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 nxdk-gles11 contributors
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV2A texture swizzling: a linear image converted to the GPU's swizzled (Z-order) layout and back. A swizzled texture
// stores its pixels in Z-order (Morton order): a pixel's offset interleaves the bits of its coordinates, lowest first
// (x0 y0 z0 x1 y1 z1 ...), which keeps neighbouring texels close in the texture cache. Sizes are powers of two for the
// textures the GPU reads swizzled; other sizes are accepted and laid out as Nouveau's nv30 code does.

#pragma once

#include <cstdint>

namespace xodk::graphics::gpu {

// A box of width x height x depth pixels between a linear layout (rows rowPitch bytes apart, slices slicePitch bytes
// apart, used only when depth > 1) and the swizzled layout.
void SwizzleBox(const uint8_t *linear, unsigned int width, unsigned int height, unsigned int depth, uint8_t *swizzled, unsigned int rowPitch,
                unsigned int slicePitch, unsigned int bytesPerPixel);
void UnswizzleBox(const uint8_t *swizzled, unsigned int width, unsigned int height, unsigned int depth, uint8_t *linear, unsigned int rowPitch,
                  unsigned int slicePitch, unsigned int bytesPerPixel);

// A two-dimensional image (one slice).
inline void SwizzleRectangle(const uint8_t *linear, unsigned int width, unsigned int height, uint8_t *swizzled, unsigned int pitch,
                             unsigned int bytesPerPixel)
{
    SwizzleBox(linear, width, height, 1, swizzled, pitch, 0, bytesPerPixel);
}

inline void UnswizzleRectangle(const uint8_t *swizzled, unsigned int width, unsigned int height, uint8_t *linear, unsigned int pitch,
                               unsigned int bytesPerPixel)
{
    UnswizzleBox(swizzled, width, height, 1, linear, pitch, 0, bytesPerPixel);
}

// Part of a swizzled texture: the linear box of width x height x depth pixels (rows rowPitch bytes apart, slices
// slicePitch apart) goes to (or comes from) texels x to x + width, y to y + height, z to z + depth of a swizzled texture
// of textureWidth x textureHeight x textureDepth (powers of two), the other texels unchanged. For glTexSubImage and
// updates of part of a texture; the box must lie inside the texture.
struct SwizzledBox {
    unsigned int x;
    unsigned int y;
    unsigned int z;
    unsigned int width;
    unsigned int height;
    unsigned int depth;
};

void SwizzleSubBox(const uint8_t *linear, unsigned int rowPitch, unsigned int slicePitch, const SwizzledBox &box, uint8_t *swizzled,
                   unsigned int textureWidth, unsigned int textureHeight, unsigned int textureDepth, unsigned int bytesPerPixel);
void UnswizzleSubBox(const uint8_t *swizzled, unsigned int textureWidth, unsigned int textureHeight, unsigned int textureDepth,
                     const SwizzledBox &box, uint8_t *linear, unsigned int rowPitch, unsigned int slicePitch, unsigned int bytesPerPixel);

}  // namespace xodk::graphics::gpu
