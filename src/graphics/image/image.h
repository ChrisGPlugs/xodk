// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/graphics/image.hpp>: PNG, JPEG, BMP and TGA images decoded into A8R8G8B8 pixels (0xAARRGGBB, rows
// width * 4 bytes apart), and copied into GPU memory as a texture; compressed images (DXT blocks with their mipmap
// levels) read from and written to DDS files or compressed from pixels. Each function calls its C++ twin.

#pragma once

#include <stdbool.h>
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
    XODK_IMAGE_LOAD_UNSUPPORTED = 5,  // a DDS file of another kind than DXT1 to DXT5 in 2D or a whole cube map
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

// --- Compressed images

typedef enum xodk_image_compressed_format {
    XODK_IMAGE_DXT1 = 0,             // colour only
    XODK_IMAGE_DXT1_WITH_ALPHA = 1,  // colour, each texel opaque or transparent
    XODK_IMAGE_DXT3 = 2,             // colour and 4 bits of alpha a texel
    XODK_IMAGE_DXT5 = 3,             // colour and interpolated alpha
} xodk_image_compressed_format;

const char *xodk_image_describe_compressed_format(xodk_image_compressed_format format);

typedef enum xodk_image_mipmaps {
    XODK_IMAGE_MIPMAPS_NONE = 0,
    XODK_IMAGE_MIPMAPS_ALL = 1,  // every level down to 1 x 1
} xodk_image_mipmaps;

typedef enum xodk_image_compression_quality {
    XODK_IMAGE_COMPRESSION_FAST = 0,
    XODK_IMAGE_COMPRESSION_BEST = 1,
} xodk_image_compression_quality;

// A compressed image the DDS and compression functions fill in; xodk_image_free_compressed releases its blocks. Its
// blocks are face after face (1, or 6 for a cube map: +X, -X, +Y, -Y, +Z, -Z), each face's levels largest first.
typedef struct xodk_compressed_image {
    uint32_t width;
    uint32_t height;
    xodk_image_compressed_format format;
    bool premultiplied_alpha;
    uint32_t face_count;
    uint32_t level_count;
    uint8_t *blocks;
    size_t bytes;
} xodk_compressed_image;

// One level of one face; blocks is null when the image has no such face or level.
typedef struct xodk_compressed_level {
    uint32_t width;
    uint32_t height;
    const uint8_t *blocks;
    size_t bytes;
} xodk_compressed_level;

xodk_compressed_level xodk_image_find_level(const xodk_compressed_image *image, uint32_t face, uint32_t level);
xodk_image_load_result xodk_image_load_dds(const char *path, xodk_compressed_image *image);
xodk_image_load_result xodk_image_load_dds_from_memory(const void *data, size_t bytes, xodk_compressed_image *image);
bool xodk_image_save_dds(const xodk_compressed_image *image, const char *path);
xodk_image_compressed_format xodk_image_choose_compressed_format(const xodk_image *image);
bool xodk_image_compress(const xodk_image *image, xodk_image_compressed_format format, xodk_image_mipmaps mipmaps,
                         xodk_image_compression_quality quality, xodk_compressed_image *compressed);
// faces: six images, square and of one size.
bool xodk_image_compress_cube_map(const xodk_image *faces, xodk_image_compressed_format format, xodk_image_mipmaps mipmaps,
                                  xodk_image_compression_quality quality, xodk_compressed_image *compressed);
void xodk_image_free_compressed(xodk_compressed_image *image);

#ifdef __cplusplus
}
#endif
