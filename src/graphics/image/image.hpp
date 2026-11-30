// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Images for titles: PNG, JPEG, BMP and TGA files (or the same in memory) decoded into the A8R8G8B8 pixels the GPU and
// the framebuffer take, and copied into GPU memory as a texture. The C API is <xodk/graphics/image.h>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace xodk::graphics::image {

enum class LoadResult : uint8_t {
    SUCCESS,
    CANNOT_OPEN,     // no such file, or it cannot be opened
    READ_FAILED,     // the file could not be read to its end
    UNREADABLE,      // not a PNG, JPEG, BMP or TGA image, or a damaged one
    OUT_OF_MEMORY,
};

[[nodiscard]] const char *DescribeLoadResult(LoadResult result);

// width x height pixels, row after row with no gap (pitch width * 4 bytes), each 0xAARRGGBB: A8R8G8B8, the GPU's and the
// framebuffer's 32-bit format. An image without alpha is opaque (alpha 0xFF).
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint32_t> pixels;
};

// Decodes the image file at path, or the image file's bytes at data, into image.
[[nodiscard]] LoadResult Load(const char *path, Image *image);
[[nodiscard]] LoadResult LoadFromMemory(const void *data, size_t bytes, Image *image);

enum class TextureLayout : uint8_t {
    LINEAR,    // rows as in the image (a linear A8R8G8B8 texture; any size)
    SWIZZLED,  // the GPU's swizzled order (a swizzled A8R8G8B8 texture; width and height powers of two)
};

// The image's pixels copied into new GPU memory (gpu::AllocateMemory) in layout, or null when there is no memory or a
// swizzled texture's sides are not powers of two. Free it with gpu::FreeMemory.
[[nodiscard]] void *CreateTexture(const Image &image, TextureLayout layout);

}  // namespace xodk::graphics::image
