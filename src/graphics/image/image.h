// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/graphics/image.hpp>: PNG, JPEG, BMP and TGA images decoded into A8R8G8B8 pixels (0xAARRGGBB, rows
// width * 4 bytes apart), and copied into GPU memory as a texture. Each function calls its C++ twin.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_image_load_result {
    XODK_IMAGE_LOAD_SUCCESS = 0,
    XODK_IMAGE_LOAD_CANNOT_OPEN = 1,
    XODK_IMAGE_LOAD_READ_FAILED = 2,
    XODK_IMAGE_LOAD_UNREADABLE = 3,
    XODK_IMAGE_LOAD_OUT_OF_MEMORY = 4,
} xodk_image_load_result;

typedef enum xodk_image_texture_layout {
    XODK_IMAGE_TEXTURE_LINEAR = 0,
    XODK_IMAGE_TEXTURE_SWIZZLED = 1,  // width and height powers of two
} xodk_image_texture_layout;

// An image the load functions fill in; xodk_image_free releases its pixels.
typedef struct xodk_image {
    uint32_t width;
    uint32_t height;
    uint32_t *pixels;
} xodk_image;

const char *xodk_image_describe_load_result(xodk_image_load_result result);
xodk_image_load_result xodk_image_load(const char *path, xodk_image *image);
xodk_image_load_result xodk_image_load_from_memory(const void *data, size_t bytes, xodk_image *image);
void xodk_image_free(xodk_image *image);

// The image copied into new GPU memory (free it with xodk_gpu_free_memory), or null.
void *xodk_image_create_texture(const xodk_image *image, xodk_image_texture_layout layout);

#ifdef __cplusplus
}
#endif
