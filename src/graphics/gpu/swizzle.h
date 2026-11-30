// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 nxdk-gles11 contributors
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/graphics/swizzle.hpp>: NV2A texture swizzling, a linear image converted to the GPU's swizzled
// (Z-order) layout and back.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A box of width x height x depth pixels between a linear layout (rows row_pitch bytes apart, slices slice_pitch bytes
// apart, used only when depth > 1) and the swizzled layout.
void xodk_gpu_swizzle_box(const uint8_t *linear, unsigned int width, unsigned int height, unsigned int depth, uint8_t *swizzled,
                          unsigned int row_pitch, unsigned int slice_pitch, unsigned int bytes_per_pixel);
void xodk_gpu_unswizzle_box(const uint8_t *swizzled, unsigned int width, unsigned int height, unsigned int depth, uint8_t *linear,
                            unsigned int row_pitch, unsigned int slice_pitch, unsigned int bytes_per_pixel);

// A two-dimensional image (one slice).
void xodk_gpu_swizzle_rectangle(const uint8_t *linear, unsigned int width, unsigned int height, uint8_t *swizzled, unsigned int pitch,
                                unsigned int bytes_per_pixel);
void xodk_gpu_unswizzle_rectangle(const uint8_t *swizzled, unsigned int width, unsigned int height, uint8_t *linear, unsigned int pitch,
                                  unsigned int bytes_per_pixel);

// Part of a swizzled texture of texture_width x texture_height x texture_depth (powers of two): the linear box of
// width x height x depth pixels goes to (or comes from) texels x, y, z on; the other texels are unchanged.
typedef struct xodk_gpu_swizzled_box {
    unsigned int x;
    unsigned int y;
    unsigned int z;
    unsigned int width;
    unsigned int height;
    unsigned int depth;
} xodk_gpu_swizzled_box;

void xodk_gpu_swizzle_sub_box(const uint8_t *linear, unsigned int row_pitch, unsigned int slice_pitch, const xodk_gpu_swizzled_box *box,
                              uint8_t *swizzled, unsigned int texture_width, unsigned int texture_height, unsigned int texture_depth,
                              unsigned int bytes_per_pixel);
void xodk_gpu_unswizzle_sub_box(const uint8_t *swizzled, unsigned int texture_width, unsigned int texture_height, unsigned int texture_depth,
                                const xodk_gpu_swizzled_box *box, uint8_t *linear, unsigned int row_pitch, unsigned int slice_pitch,
                                unsigned int bytes_per_pixel);

#ifdef __cplusplus
}
#endif
